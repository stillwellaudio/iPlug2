/*
 ==============================================================================
 
 This file is part of the iPlug 2 library. Copyright (C) the iPlug 2 developers. 
 
 See LICENSE.txt for  more info.
 
 ==============================================================================
*/

#include "IPlugAAX.h"
#include "IPlugAAXBusLayout.h"
#include "IPlugAAX_view_interface.h"
#include "AAX_CBinaryTaperDelegate.h"
#include "AAX_CBinaryDisplayDelegate.h"
#include "AAX_CStringDisplayDelegate.h"
#include "AAX_CLinearTaperDelegate.h"

// custom taper for IParam::kTypeDouble
#include "IPlugAAX_TaperDelegate.h"
#include "AAX_CNumberDisplayDelegate.h"
#include "AAX_CUnitDisplayDelegateDecorator.h"

#include "config.h"

using namespace iplug;

namespace
{
  // Keep the AAX bypass overlap very short. A long overlap reduces clicks,
  // but can expose audible cancellation when the processed and dry paths are
  // close in level yet not sample-identical.
  constexpr int kAAXBypassFadeSamples = 64;
}

AAX_CEffectParameters *AAX_CALLBACK IPlugAAX::Create()
{
  return MakePlug(InstanceInfo());
}

void AAX_CEffectGUI_IPLUG::CreateViewContents() 
{
  TRACE
  mPlug = dynamic_cast<IPlugAAX*>(GetEffectParameters());  
}

void AAX_CEffectGUI_IPLUG::CreateViewContainer()
{
  TRACE
  
  void* pWindow = GetViewContainerPtr();
  
  if (pWindow && mPlug->HasUI())
  {
    mPlug->OpenWindow(pWindow);
    
    IPlugAAXView_Interface* pViewInterface = (IPlugAAXView_Interface*) mPlug->GetAAXViewInterface();
    
    if(pViewInterface)
      pViewInterface->SetViewContainer(GetViewContainer());
  }
}

void AAX_CEffectGUI_IPLUG::DeleteViewContainer() 
{
  mPlug->CloseWindow();
}

AAX_Result AAX_CEffectGUI_IPLUG::GetViewSize(AAX_Point* pNewViewSize) const
{
  if (mPlug->HasUI())
  {
    pNewViewSize->horz = (float) mPlug->GetEditorWidth();
    pNewViewSize->vert = (float) mPlug->GetEditorHeight();
  }
  
  return AAX_SUCCESS; 
}

AAX_Result AAX_CEffectGUI_IPLUG::ParameterUpdated(AAX_CParamID paramID)
{
  return AAX_SUCCESS;
} 

AAX_IEffectGUI* AAX_CALLBACK AAX_CEffectGUI_IPLUG::Create()
{
  return new AAX_CEffectGUI_IPLUG;
}

AAX_Result AAX_CEffectGUI_IPLUG::SetControlHighlightInfo(AAX_CParamID paramID, AAX_CBoolean iIsHighlighted, AAX_EHighlightColor iColor)
{
  IPlugAAXView_Interface* pViewInterface = (IPlugAAXView_Interface*) mPlug->GetAAXViewInterface();
  
  if (pViewInterface)
  {
    int paramIdx = atoi(paramID) - kAAXParamIdxOffset;

    if (paramIdx != kNoParameter)
    {
      pViewInterface->SetPTParameterHighlight(paramIdx, (bool) iIsHighlighted, (int) iColor);
    }
    
    return AAX_SUCCESS;
  }
  
  return AAX_ERROR_INVALID_PARAMETER_ID;
}

#pragma mark IPlugAAX Construct

IPlugAAX::IPlugAAX(const InstanceInfo& info, const Config& config)
: IPlugAPIBase(config, kAPIAAX)
, IPlugProcessor(config, kAPIAAX)
{
  Trace(TRACELOC, "%s%s", config.pluginName, config.channelIOStr);

  if (!HasBusLayouts())
  {
    SetChannelConnections(ERoute::kInput, 0, MaxNChannels(ERoute::kInput), true);
    SetChannelConnections(ERoute::kOutput, 0, MaxNChannels(ERoute::kOutput), true);
  }
  else
    mBusLayoutOutputPointers.resize(static_cast<size_t>(MaxNChannels(ERoute::kOutput)), nullptr);
  
  // IPlugMidi.h's DEFAULT_BLOCK_SIZE macro is only 512. Opt-in instances must
  // prepare the SDK's full ProcessProc range off-thread, including AudioSuite.
  SetBlockSize(HasBusLayouts() ? (1 << AAX_eAudioBufferLengthNative_Max) : DEFAULT_BLOCK_SIZE);
  InitLatencyDelay();
  ResizeBypassFadeBuffers(GetBlockSize());

  mMaxNChansForMainInputBus = MaxNChannelsForBus(kInput, 0);
  
  CreateTimer();
}

IPlugAAX::~IPlugAAX()
{
  mParamIDs.Empty(true);
}

AAX_Result IPlugAAX::EffectInit()
{ 
  TRACE

  if (GetHost() == kHostUninit)
    SetHost("ProTools", 0); // TODO:vendor version correct?
    
  AAX_CString bypassID = NULL;
  this->GetMasterBypassParameter(&bypassID);
  mBypassParameter = new AAX_CParameter<bool>(bypassID.CString(), 
                                              AAX_CString("Master Bypass"), 
                                              false, 
                                              AAX_CBinaryTaperDelegate<bool>(),
                                              AAX_CBinaryDisplayDelegate<bool>("bypass", "on"), 
                                              true);
  mBypassParameter->SetNumberOfSteps(2);
  mBypassParameter->SetType(AAX_eParameterType_Discrete);
  mParameterManager.AddParameter(mBypassParameter);
      
  for (int i=0; i<NParams(); i++)
  {
    IParam* pParam = GetParam(i);
    AAX_IParameter* pAAXParam = nullptr;
    
    WDL_String* pParamIDStr = new WDL_String("_", 1);
    pParamIDStr->SetFormatted(MAX_AAX_PARAMID_LEN, "%i", i+kAAXParamIdxOffset);
    mParamIDs.Add(pParamIDStr);
    
    switch (pParam->Type())
    {
      case IParam::kTypeDouble:
      {
        pAAXParam = new AAX_CParameter<double>(pParamIDStr->Get(),
                                          AAX_CString(pParam->GetName()),
                                          pParam->GetDefault(),
                                          AAX_CIPlugTaperDelegate<double>(*pParam),
                                          AAX_CUnitDisplayDelegateDecorator<double>(AAX_CNumberDisplayDelegate<double>(), AAX_CString(pParam->GetLabel())),
                                          pParam->GetCanAutomate());
        
        pAAXParam->SetNumberOfSteps(128); // TODO: check this https://developer.digidesign.com/index.php?L1=5&L2=13&L3=56
        pAAXParam->SetType(AAX_eParameterType_Continuous);

        break;
      }
      case IParam::kTypeInt:
      {
        pAAXParam = new AAX_CParameter<int>(pParamIDStr->Get(),
                                        AAX_CString(pParam->GetName()),
                                        (int)pParam->GetDefault(),
                                        AAX_CLinearTaperDelegate<int,1>((int)pParam->GetMin(), (int)pParam->GetMax()),
                                        AAX_CUnitDisplayDelegateDecorator<int>(AAX_CNumberDisplayDelegate<int,0>(), AAX_CString(pParam->GetLabel())),
                                        pParam->GetCanAutomate());
        
        pAAXParam->SetNumberOfSteps(128);
        pAAXParam->SetType(AAX_eParameterType_Continuous);

        break;
      }
      case IParam::kTypeEnum:
      case IParam::kTypeBool: 
      {
        int nTexts = pParam->NDisplayTexts();
        
        std::map<int, AAX_CString> displayTexts;
        
        for (int j=0; j<pParam->NDisplayTexts(); j++)
        {
          double value;
          const char* text = pParam->GetDisplayTextAtIdx(j, &value);
          
          displayTexts.insert(std::pair<int, AAX_CString>(value, AAX_CString(text)));
        }
        
        pAAXParam = new AAX_CParameter<int>(pParamIDStr->Get(),
                                        AAX_CString(pParam->GetName()),
                                        (int)pParam->GetDefault(),
                                        AAX_CLinearTaperDelegate<int,1>((int) pParam->GetMin(), (int) pParam->GetMax()),
                                        AAX_CStringDisplayDelegate<int>(displayTexts),
                                        pParam->GetCanAutomate());
        
        pAAXParam->SetNumberOfSteps(nTexts);
        pAAXParam->SetType(AAX_eParameterType_Discrete);
                
        break; 
      }
      default:
        break;
    }
    
    mParameterManager.AddParameter(pAAXParam);
  }
  
  AAX_CSampleRate sr;
  Controller()->GetSampleRate(&sr);
  SetSampleRate(sr);

  if (HasBusLayouts())
  {
    AAX_EStemFormat inputStem=AAX_eStemFormat_None, outputStem=AAX_eStemFormat_None;
    if (!BusLayoutsValid() || Controller()->GetInputStemFormat(&inputStem) != AAX_SUCCESS ||
        Controller()->GetOutputStemFormat(&outputStem) != AAX_SUCCESS)
      return AAX_ERROR_INVALID_ARGUMENT;
    const auto* configuration=aaxlayouts::FindConfiguration(*GetBusLayoutPolicy(), inputStem, outputStem);
    // AAX exposes only main stems at runtime. Ambiguous pairs fail closed.
    if (!configuration) return AAX_ERROR_INVALID_ARGUMENT;
    auto candidate=*configuration;
    for (auto& buses:candidate.buses) for (auto& bus:buses)
    { AAX_EStemFormat stem; if (!aaxlayouts::ToStem(bus.layout,stem) || !aaxlayouts::FromStem(stem,bus.layout)) return AAX_ERROR_INVALID_ARGUMENT; }
    if (!CommitBusLayout(std::move(candidate))) return AAX_ERROR_INVALID_ARGUMENT;
  }
  OnReset();
  mEffectInitialized.store(true, std::memory_order_release);
  
  return AAX_SUCCESS;
}

AAX_Result IPlugAAX::UpdateParameterNormalizedValue(AAX_CParamID paramID, double iValue, AAX_EUpdateSource iSource)
{
  TRACE
  
  AAX_Result  result = AAX_SUCCESS;
  
  AAX_IParameter* pAAXParameter = mParameterManager.GetParameterByID(paramID);
    
  if (pAAXParameter == nullptr)
    return AAX_ERROR_INVALID_PARAMETER_ID;
  
  // Store the value into the AAX parameter
  pAAXParameter->UpdateNormalizedValue(iValue);
  
  int paramIdx = atoi(paramID) - kAAXParamIdxOffset;
  
  if ((paramIdx > kNoParameter) && (paramIdx < NParams())) 
  {
    ENTER_PARAMS_MUTEX
    GetParam(paramIdx)->SetNormalized(iValue);
    SendParameterValueFromAPI(paramIdx, iValue, true);
    OnParamChange(paramIdx, kHost);
    LEAVE_PARAMS_MUTEX
  }
  
  // Now the control has changed
  result = mPacketDispatcher.SetDirty(paramID);
  
  mNumPlugInChanges++;
  
  return result;
}

void IPlugAAX::RenderAudio(AAX_SIPlugRenderInfo* pRenderInfo, const TParamValPair* inSynchronizedParamValues[], int32_t inNumSynchronizedParamValues)
{
  TRACE
  (void) inSynchronizedParamValues;
  (void) inNumSynchronizedParamValues;
  if (!pRenderInfo || !pRenderInfo->mNumSamples) return;

  // Get bypass parameter value
  bool bypass;
  mBypassParameter->GetValueAsBool(&bypass);
  
  const int32_t numSamples=*(pRenderInfo->mNumSamples);
  if (numSamples <= 0) return;
  const auto clearLayoutOutputs=[&]() {
    const auto* active=GetActiveBusLayoutConfiguration();
    if (!active || !pRenderInfo->mAudioOutputs || numSamples<=0) return;
    int channel=0;
    for (const auto& bus:active->buses[kOutput])
      for (uint32_t c=0;c<bus.layout.NChannels();++c,++channel)
        if (pRenderInfo->mAudioOutputs[channel])
          memset(pRenderInfo->mAudioOutputs[channel],0,static_cast<size_t>(numSamples)*sizeof(float));
  };
  AAX_EStemFormat inFormat=AAX_eStemFormat_None, outFormat=AAX_eStemFormat_None;
  const auto inputStatus=Controller()->GetInputStemFormat(&inFormat);
  const auto outputStatus=Controller()->GetOutputStemFormat(&outFormat);
  if (HasBusLayouts() && (inputStatus!=AAX_SUCCESS || outputStatus!=AAX_SUCCESS))
  { clearLayoutOutputs(); return; }
  
  if (DoesMIDIIn()) 
  {
    AAX_IMIDINode* pMidiIn = pRenderInfo->mInputNode;
    AAX_CMidiStream* pMidiBuffer = pMidiIn->GetNodeBuffer();
    AAX_CMidiPacket* pMidiPacket = pMidiBuffer->mBuffer;
    uint32_t packets_count = pMidiBuffer->mBufferSize;
    
    for (auto i = 0; i<packets_count; i++, pMidiPacket++)
    {
      IMidiMsg msg(pMidiPacket->mTimestamp, pMidiPacket->mData[0], pMidiPacket->mData[1], pMidiPacket->mData[2]);
      ProcessMidiMsg(msg);
      mMidiMsgsFromProcessor.Push(msg);
    }
  }
  
  AAX_IMIDINode* pTransportNode = pRenderInfo->mTransportNode;
  mTransport = pTransportNode->GetTransport();

  int32_t numInChannels = AAX_STEM_FORMAT_CHANNEL_COUNT(inFormat);
  int32_t numOutChannels = AAX_STEM_FORMAT_CHANNEL_COUNT(outFormat);

  if (numSamples > GetBlockSize())
  {
    if (HasBusLayouts())
    {
      clearLayoutOutputs();
      return; // Never allocate on the AAX render thread.
    }
    SetBlockSize(numSamples);
    ResizeBypassFadeBuffers(numSamples);
    OnReset();
  }

  int maxNOutChans = MaxNChannels(ERoute::kOutput);

  if (HasBusLayouts())
  {
    const auto* active=GetActiveBusLayoutConfiguration();
    const int mainInputCount=(active && !active->buses[kInput].empty()) ? static_cast<int>(active->buses[kInput][0].layout.NChannels()) : 0;
    const int mainOutputCount=(active && !active->buses[kOutput].empty()) ? static_cast<int>(active->buses[kOutput][0].layout.NChannels()) : 0;
    if (!active || numInChannels != (mainInputCount ? mainInputCount : mainOutputCount) || numOutChannels != mainOutputCount ||
        (!active->buses[kInput].empty() && !pRenderInfo->mAudioInputs) || !pRenderInfo->mAudioOutputs || !BeginBusLayoutBlock(numSamples)) return;
    int mainInputOffset=0;
    for (size_t bus=0; bus<GetActiveBusLayoutConfiguration()->buses[kInput].size(); ++bus)
    {
      const auto* layout=GetActiveBusLayout(kInput, static_cast<int>(bus));
      const int count=layout ? static_cast<int>(layout->layout.NChannels()) : 0;
      float** buffers=nullptr;
      if (layout && layout->role == BusRole::Sidechain)
      {
        const int sideChain=(pRenderInfo->mSideChainP ? *pRenderInfo->mSideChainP : 0);
        if (sideChain > 0)
        {
          if (sideChain != mainInputCount) return;
          buffers=pRenderInfo->mAudioInputs + sideChain;
        }
      }
      else { buffers=pRenderInfo->mAudioInputs + mainInputOffset; mainInputOffset += count; }
      if (!AttachBusBuffers(kInput, static_cast<int>(bus), count, buffers, numSamples)) return;
    }
    int hostOutputOffset=0;
    for (size_t bus=0; bus<GetActiveBusLayoutConfiguration()->buses[kOutput].size(); ++bus)
    {
      const auto* layout=GetActiveBusLayout(kOutput, static_cast<int>(bus));
      const int count=layout ? static_cast<int>(layout->layout.NChannels()) : 0;
      float** buffers=pRenderInfo->mAudioOutputs + hostOutputOffset;
      const int reserved=GetBusBufferOffset(kOutput, static_cast<int>(bus));
      for (int channel=0; channel<count; ++channel) mBusLayoutOutputPointers[static_cast<size_t>(reserved+channel)]=buffers[channel];
      hostOutputOffset += count;
      if (!AttachBusBuffers(kOutput, static_cast<int>(bus), count, buffers, numSamples)) return;
    }
  }
  else
  {
  if (!IsInstrument())
  {
    SetChannelConnections(ERoute::kInput, 0, numInChannels, true);
    SetChannelConnections(ERoute::kInput, numInChannels, MaxNChannels(ERoute::kInput) - numInChannels, false);
    
    int sideChainChannel = HasSidechainInput() ? *pRenderInfo->mSideChainP : 0;

    if (sideChainChannel)
    {
      // Fix: Attach sidechain to channel immediately after main inputs (numInChannels),
      // not at mMaxNChansForMainInputBus which may be larger due to other I/O configs.
      // See: docs/iPlug2-AAX-Sidechain-Bug.md for upstream issue details.
      SetChannelConnections(ERoute::kInput, numInChannels, 1, true);
      AttachBuffers(ERoute::kInput, 0, numInChannels, pRenderInfo->mAudioInputs, numSamples);
      AttachBuffers(ERoute::kInput, numInChannels, 1, pRenderInfo->mAudioInputs + sideChainChannel, numSamples);
    }
    else
      AttachBuffers(ERoute::kInput, 0, numInChannels, pRenderInfo->mAudioInputs, numSamples);
  }
    
  SetChannelConnections(ERoute::kOutput, 0, maxNOutChans, true);
  
  if (MaxNBuses(kOutput) == 1) // single output bus, only connect available channels
  {
    SetChannelConnections(ERoute::kOutput, numOutChannels, maxNOutChans - numOutChannels, false);
    AttachBuffers(ERoute::kOutput, 0, maxNOutChans, pRenderInfo->mAudioOutputs, numSamples);
  }
  else // multi output buses, connect all buffers including AOS
  {
    AttachBuffers(ERoute::kOutput, 0, maxNOutChans, pRenderInfo->mAudioOutputs, numSamples);
  }
  }

  const bool handlesHostBypassInternally = HandlesHostBypassInternally();
  const bool previousBypassed = GetBypassed();
  const bool bypassChanged = (bypass != previousBypassed);

  if (bypassChanged)
  {
    OnHostBypassChanged(bypass);

    if (handlesHostBypassInternally)
    {
      SetBypassed(bypass);
      mBypassFadeActive = false;
      mBypassFadePos = 0;
    }
    else
    {
      mBypassFadeActive = true;
      mBypassFadeToDry = bypass;
      mBypassFadePos = 0;
      const int fadeLength = static_cast<int>(GetSampleRate() * 0.01);
      mBypassFadeLength = fadeLength > 0 ? fadeLength : 1;
    }
  }

  const bool bypassFadeActive = mBypassFadeActive && !handlesHostBypassInternally;
  
  if (bypassFadeActive)
  {
    int32_t num, denom;
    int64_t ppqPos, samplePos, cStart, cEnd;
    ITimeInfo timeInfo;

    mTransport->GetCurrentTempo(&timeInfo.mTempo);
    mTransport->IsTransportPlaying(&timeInfo.mTransportIsRunning);

    mTransport->GetCurrentMeter(&num, &denom);
    timeInfo.mNumerator = (int) num;
    timeInfo.mDenominator = (int) denom;

    mTransport->GetCurrentTickPosition(&ppqPos);
    timeInfo.mPPQPos = (double) ppqPos / 960000.0;

    if(timeInfo.mPPQPos < 0)
      timeInfo.mPPQPos = 0;

    mTransport->GetCurrentNativeSampleLocation(&samplePos);
    timeInfo.mSamplePos = (double) samplePos;

    mTransport->GetCurrentLoopPosition(&timeInfo.mTransportLoopEnabled, &cStart, &cEnd);
    timeInfo.mCycleStart = (double) cStart / 960000.0;
    timeInfo.mCycleEnd = (double) cEnd / 960000.0;

    SetTimeInfo(timeInfo);

    IMidiMsg msg;

    while (mMidiMsgsFromEditor.Pop(msg))
    {
      ProcessMidiMsg(msg);
    }

    mMeterLevelIn = GetInputBufferMaxValue(pRenderInfo, numSamples);
    mMeterLevelGR = 0.;

    ENTER_PARAMS_MUTEX

    auto copyWetScratch = [&]()
    {
      for (int ch = 0; ch < maxNOutChans; ++ch)
      {
        if (IsChannelConnected(ERoute::kOutput, ch))
        {
          memcpy(mBypassFadeWetBuffers[static_cast<size_t>(ch)].Get(),
                 GetScratchData(ERoute::kOutput)[ch],
                 numSamples * sizeof(sample));
        }
      }
    };

    auto copyDryScratch = [&]()
    {
      for (int ch = 0; ch < maxNOutChans; ++ch)
      {
        if (IsChannelConnected(ERoute::kOutput, ch))
        {
          memcpy(mBypassFadeDryBuffers[static_cast<size_t>(ch)].Get(),
                 GetScratchData(ERoute::kOutput)[ch],
                 numSamples * sizeof(sample));
        }
      }
    };

    // Render the "from" state first, then flip to the target state before
    // capturing the destination side of the transition.
    if (bypassChanged && bypass)
    {
      ProcessBuffers((sample) 0.0, numSamples);
      copyWetScratch();

      SetBypassed(true);
      ProcessWhileBypassed(GetScratchData(ERoute::kInput), numSamples);
      PassThroughBuffers((sample) 0.0, numSamples);
      copyDryScratch();
    }
    else if (bypassChanged && !bypass)
    {
      PassThroughBuffers((sample) 0.0, numSamples);
      copyDryScratch();

      SetBypassed(false);
      ProcessBuffers((sample) 0.0, numSamples);
      copyWetScratch();
    }
    else
    {
      ProcessBuffers((sample) 0.0, numSamples);
      copyWetScratch();

      if (bypass)
        ProcessWhileBypassed(GetScratchData(ERoute::kInput), numSamples);

      PassThroughBuffers((sample) 0.0, numSamples);
      copyDryScratch();
    }

    LEAVE_PARAMS_MUTEX

    for (int ch = 0; ch < maxNOutChans; ++ch)
    {
      if (!IsChannelConnected(ERoute::kOutput, ch))
        continue;

      float* dest = HasBusLayouts() ? mBusLayoutOutputPointers[static_cast<size_t>(ch)] : pRenderInfo->mAudioOutputs[ch];
      if (!dest) continue;
      sample* wet = mBypassFadeWetBuffers[static_cast<size_t>(ch)].Get();
      sample* dry = mBypassFadeDryBuffers[static_cast<size_t>(ch)].Get();

      for (int s = 0; s < numSamples; ++s)
      {
        double t = static_cast<double>(mBypassFadePos + s) / static_cast<double>(mBypassFadeLength);
        if (t > 1.0)
          t = 1.0;

        const double dryMix = mBypassFadeToDry ? t : (1.0 - t);
        const double wetMix = 1.0 - dryMix;
        dest[s] = static_cast<sample>(wet[s] * wetMix + dry[s] * dryMix);
      }
    }

    mBypassFadePos += numSamples;
    if (mBypassFadePos >= mBypassFadeLength)
    {
      mBypassFadeActive = false;
      mBypassFadePos = 0;
    }

    mMeterLevelOut = GetOutputBufferMaxValue(pRenderInfo, numSamples);
    *pRenderInfo->mMeters[0] = fmax(mMeterLevelIn, *pRenderInfo->mMeters[0]);
    *pRenderInfo->mMeters[1] = fmax(mMeterLevelOut, *pRenderInfo->mMeters[1]);
    if(strcmp(AAX_PLUG_CATEGORY_STR, "Dynamics") == 0)
      *pRenderInfo->mMeters[2] = fmax(mMeterLevelGR, *pRenderInfo->mMeters[2]);
  }
  else if (bypass && !handlesHostBypassInternally) {
    if (!previousBypassed)
      SetBypassed(true);

    mMeterLevelIn = GetInputBufferMaxValue(pRenderInfo, numSamples);
    mMeterLevelGR = 0.;
    ENTER_PARAMS_MUTEX
    ProcessWhileBypassed(GetScratchData(ERoute::kInput), numSamples);
    PassThroughBuffers(0.0f, numSamples);
    LEAVE_PARAMS_MUTEX
    mMeterLevelOut = GetOutputBufferMaxValue(pRenderInfo, numSamples);
    *pRenderInfo->mMeters[0] = fmax(mMeterLevelIn, *pRenderInfo->mMeters[0]);
    *pRenderInfo->mMeters[1] = fmax(mMeterLevelOut, *pRenderInfo->mMeters[1]);
    if(strcmp(AAX_PLUG_CATEGORY_STR, "Dynamics") == 0)
      *pRenderInfo->mMeters[2] = fmax(mMeterLevelGR, *pRenderInfo->mMeters[2]);
  }
  else 
  {
    if (!handlesHostBypassInternally && previousBypassed)
      SetBypassed(false);

    int32_t num, denom;
    int64_t ppqPos, samplePos, cStart, cEnd;
    ITimeInfo timeInfo;
    
    mTransport->GetCurrentTempo(&timeInfo.mTempo);
    mTransport->IsTransportPlaying(&timeInfo.mTransportIsRunning);
    
    mTransport->GetCurrentMeter(&num, &denom);
    timeInfo.mNumerator = (int) num;
    timeInfo.mDenominator = (int) denom;
    
    mTransport->GetCurrentTickPosition(&ppqPos);
    timeInfo.mPPQPos = (double) ppqPos / 960000.0;
    
    if(timeInfo.mPPQPos < 0)
      timeInfo.mPPQPos = 0;
 
    mTransport->GetCurrentNativeSampleLocation(&samplePos);
    timeInfo.mSamplePos = (double) samplePos;
    
    mTransport->GetCurrentLoopPosition(&timeInfo.mTransportLoopEnabled, &cStart, &cEnd);
    timeInfo.mCycleStart = (double) cStart / 960000.0;
    timeInfo.mCycleEnd = (double) cEnd / 960000.0;
    
    SetTimeInfo(timeInfo);
    //timeInfo.mLastBar ??
    
    IMidiMsg msg;
    
    while (mMidiMsgsFromEditor.Pop(msg))
    {
      ProcessMidiMsg(msg);
    }
    
    mMeterLevelIn = GetInputBufferMaxValue(pRenderInfo, numSamples);
    mMeterLevelGR = 0.;
    ENTER_PARAMS_MUTEX
    ProcessBuffers(0.0f, numSamples);
    // Keep the dry latency line in sync while the wet path is active so
    // host-driven wet/dry bypass fades do not pick up stale delayed input.
    if (!handlesHostBypassInternally)
      PassThroughBuffers(PLUG_SAMPLE_DST(0.), numSamples);
    LEAVE_PARAMS_MUTEX
    mMeterLevelOut = GetOutputBufferMaxValue(pRenderInfo, numSamples);
    *pRenderInfo->mMeters[0] = fmax(mMeterLevelIn, *pRenderInfo->mMeters[0]);
    *pRenderInfo->mMeters[1] = fmax(mMeterLevelOut, *pRenderInfo->mMeters[1]);
    if(strcmp(AAX_PLUG_CATEGORY_STR, "Dynamics") == 0)
      *pRenderInfo->mMeters[2] = fmax(mMeterLevelGR, *pRenderInfo->mMeters[2]);
  }
  
  // Midi Out
  if (DoesMIDIOut())
  {
    AAX_IMIDINode* midiOut = pRenderInfo->mOutputNode;
    
    if(midiOut)
    {
      //MIDI
      if (!mMidiOutputQueue.Empty())
      {        
        while (!mMidiOutputQueue.Empty())
        {
          IMidiMsg& msg = mMidiOutputQueue.Peek();
          
          AAX_CMidiPacket packet;
          
          packet.mIsImmediate = true; // TODO: how does this affect sample accuracy?
          
          packet.mTimestamp = (uint32_t) msg.mOffset;
          packet.mLength = 3;
          
          packet.mData[0] = msg.mStatus;
          packet.mData[1] = msg.mData1;
          packet.mData[2] = msg.mData2;
          
          midiOut->PostMIDIPacket (&packet);
          
          mMidiOutputQueue.Remove();
        }
      }
      
      mMidiOutputQueue.Flush(numSamples);
      
      //Output SYSEX from the editor, which has bypassed ProcessSysEx()
      if(mSysExDataFromEditor.ElementsAvailable())
      {
        while (mSysExDataFromEditor.Pop(mSysexBuf))
        {
          int numPackets = (int) ceil((float) mSysexBuf.mSize/4.); // each packet can store 4 bytes of data
          int bytesPos = 0;
          
          for (int p = 0; p < numPackets; p++)
          {
            AAX_CMidiPacket packet;
            
            packet.mTimestamp = (uint32_t) mSysexBuf.mOffset;
            packet.mIsImmediate = true;
            
            int b = 0;
            
            while (b < 4 && bytesPos < mSysexBuf.mSize)
            {
              packet.mData[b++] = mSysexBuf.mData[bytesPos++];
            }
            
            packet.mLength = (uint32_t) b;
            
            midiOut->PostMIDIPacket (&packet);
          }
        }
      }
    }
  }
}

AAX_Result IPlugAAX::GetChunkIDFromIndex(int32_t index, AAX_CTypeID* pChunkID) const
{
  if (index != 0)
  {
    *pChunkID = AAX_CTypeID(0);
    return AAX_ERROR_INVALID_CHUNK_INDEX;
  }

  *pChunkID = GetUniqueID();

  return AAX_SUCCESS;
}

AAX_Result IPlugAAX::GetChunkSize(AAX_CTypeID chunkID, uint32_t* pSize) const
{
  TRACE
    
  if (chunkID == GetUniqueID())
  {
    IByteChunk chunk;
    
    //IByteChunk::InitChunkWithIPlugVer(&IPlugChunk);
    
    if (SerializeState(chunk))
    {
      *pSize = chunk.Size();
    }
    
    return AAX_SUCCESS;
  }
  else 
  {
    *pSize = 0;
    return AAX_ERROR_INVALID_CHUNK_ID;
  }
}

AAX_Result IPlugAAX::GetChunk(AAX_CTypeID chunkID, AAX_SPlugInChunk* pChunk) const
{
  TRACE
  if (!pChunk)
    return AAX_ERROR_NULL_ARGUMENT;

  if (chunkID == GetUniqueID())
  {
    IByteChunk chunk;
    
    //IByteChunk::InitChunkWithIPlugVer(&IPlugChunk); // TODO: IPlugVer should be in chunk!
    
    if (SerializeState(chunk))
    {
      pChunk->fSize = chunk.Size();
      if (chunk.Size() > 0 && chunk.GetData())
        memcpy(pChunk->fData, chunk.GetData(), static_cast<size_t>(chunk.Size()));
      return AAX_SUCCESS;
    }
  }
  
  return AAX_ERROR_INVALID_CHUNK_ID;
}

AAX_Result IPlugAAX::SetChunk(AAX_CTypeID chunkID, const AAX_SPlugInChunk* pChunk)
{
  TRACE
  // TODO: UI thread only?
  if (!pChunk)
    return AAX_ERROR_NULL_ARGUMENT;
  
  if (chunkID == GetUniqueID())
  {    
    IByteChunk chunk;
    if (pChunk->fSize < 0 || chunk.PutBytes(pChunk->fData, pChunk->fSize) < 0)
      return AAX_ERROR_MALFORMED_CHUNK;
    int pos = 0;
    //IByteChunk::GetIPlugVerFromChunk(chunk, pos); // TODO: IPlugVer should be in chunk!

    // A transactional plug-in's chunk must be exactly one valid state. Reject
    // it before publishing, parameter resynchronization, notification or
    // change bookkeeping, and report the rejection to the host.
    if (RestoresStateTransactionally() && ValidateState(chunk, pos) != chunk.Size())
      return AAX_ERROR_MALFORMED_CHUNK;

    pos = UnserializeState(chunk, pos);
    if (RestoresStateTransactionally() && pos < 0)
      return AAX_ERROR_MALFORMED_CHUNK;
    
    for (int i = 0; i< NParams(); i++)
      SetParameterNormalizedValue(mParamIDs.Get(i)->Get(), GetParam(i)->GetNormalized());
    
    OnRestoreState();
    mNumPlugInChanges++; // necessary in order to cause CompareActiveChunk() to get called again and turn off the compare light 
    
    return AAX_SUCCESS;
  }
  
  return AAX_ERROR_INVALID_CHUNK_ID;
}

AAX_Result IPlugAAX::CompareActiveChunk(const AAX_SPlugInChunk* pChunk, AAX_CBoolean* pIsEqual) const
{
  TRACE
  if (!pChunk || !pIsEqual)
    return AAX_ERROR_NULL_ARGUMENT;

  if (pChunk->fChunkID != GetUniqueID())
  {
    *pIsEqual = true;
    return AAX_SUCCESS;
  }

  if (pChunk->fSize < 0)
  {
    *pIsEqual = false;
    return AAX_SUCCESS;
  }

  *pIsEqual = CompareStateBounded((const uint8_t*) pChunk->fData, 0, pChunk->fSize);
    
  return AAX_SUCCESS;
}

AAX_Result IPlugAAX::NotificationReceived (AAX_CTypeID type, const void* pData, uint32_t size)
{
  switch (type)
  {
    case AAX_eNotificationEvent_TrackNameChanged:
      if (pData)
        mTrackName.Set(static_cast<const AAX_IString*>(pData)->Get());
      break;
//    case AAX_eNotificationEvent_SessionBeingOpened:
//      break;
//    case AAX_eNotificationEvent_PresetOpened:
//      break;
    case AAX_eNotificationEvent_EnteringOfflineMode:
      SetRenderingOffline(true);
      break;
    case AAX_eNotificationEvent_ExitingOfflineMode:
      SetRenderingOffline(false);
      break;
//    case AAX_eNotificationEvent_SideChainBeingConnected:
//      break;
//    case AAX_eNotificationEvent_SideChainBeingDisconnected:
//      break;
    case AAX_eNotificationEvent_SignalLatencyChanged:
    {
      mHasPendingLatencyRequest.store(false, std::memory_order_release);
      int32_t hostLatency = GetLatency();
      if (Controller() && Controller()->GetSignalLatency(&hostLatency) == AAX_SUCCESS)
      {
        const int clampedLatency = hostLatency > 0 ? static_cast<int>(hostLatency) : 0;
        if (clampedLatency != GetLatency())
          IPlugProcessor::SetLatency(clampedLatency);
        OnHostLatencyChanged(clampedLatency);
      }
      break;
    }
    case AAX_eNotificationEvent_DelayCompensationState:
    {
      if (pData && size >= sizeof(int32_t))
      {
        const bool enabled = (*static_cast<const int32_t*>(pData) != 0);
        SetHostDelayCompensationEnabled(enabled);
        OnHostDelayCompensationChanged(enabled);
        if (!enabled && DefersLatencyChangesUntilHostAck() &&
            mHasPendingLatencyRequest.exchange(false, std::memory_order_acq_rel))
        {
          const int pending = mPendingLatencyRequest.load(std::memory_order_acquire);
          if (pending != GetLatency())
            IPlugProcessor::SetLatency(pending);
          OnHostLatencyChanged(pending);
        }
      }
      break;
    }
    default:
      break;
  }

  return AAX_CEffectParameters::NotificationReceived (type, pData, size);
}

void IPlugAAX::BeginInformHostOfParamChange(int idx)
{
  TRACE
  TouchParameter(mParamIDs.Get(idx)->Get());
}

void IPlugAAX::InformHostOfParamChange(int idx, double normalizedValue)
{
  TRACE
  SetParameterNormalizedValue(mParamIDs.Get(idx)->Get(), normalizedValue);
}

void IPlugAAX::EndInformHostOfParamChange(int idx)
{
  TRACE
  ReleaseParameter(mParamIDs.Get(idx)->Get());
}

bool IPlugAAX::EditorResize(int viewWidth, int viewHeight)
{
  if (HasUI())
  {
    IPlugAAXView_Interface* pViewInterface = (IPlugAAXView_Interface*) GetAAXViewInterface();
    AAX_Point oEffectViewSize;
      
    oEffectViewSize.horz = (float) viewWidth;
    oEffectViewSize.vert = (float) viewHeight;
    
    if (pViewInterface && (viewWidth != GetEditorWidth() || viewHeight != GetEditorHeight()))
    {
      auto* viewContainer = pViewInterface->GetViewContainer();
      
      if (viewContainer)
        viewContainer->SetViewSize(oEffectViewSize);
    }
    
    SetEditorSize(viewWidth, viewHeight);
  }
  
  return true;
}

void IPlugAAX::SetLatency(int latency)
{
  if (latency < 0)
    latency = 0;

  const bool initialized = mEffectInitialized.load(std::memory_order_acquire);
  if (initialized)
  {
    const bool hasPending = mHasPendingLatencyRequest.load(std::memory_order_acquire);
    if (!hasPending && latency == GetLatency())
      return;
    if (hasPending && latency == mPendingLatencyRequest.load(std::memory_order_relaxed))
      return;
  }

  // Per AAX SDK (AAX_IController::SetSignalLatency), when Delay Compensation is
  // enabled Pro Tools may defer applying the requested latency until it sends
  // AAX_eNotificationEvent_SignalLatencyChanged. Plug-ins opting into the
  // handshake wait for that notification before switching algorithmic latency.
  // Record pending state BEFORE calling SetSignalLatency so a synchronous
  // SignalLatencyChanged callback clears it cleanly instead of being overwritten.
  if (DefersLatencyChangesUntilHostAck() && initialized && GetHostDelayCompensationEnabled())
  {
    mPendingLatencyRequest.store(latency, std::memory_order_relaxed);
    mHasPendingLatencyRequest.store(true, std::memory_order_release);

    if (Controller())
      Controller()->SetSignalLatency(latency);

    return;
  }

  if (Controller())
    Controller()->SetSignalLatency(latency);

  mHasPendingLatencyRequest.store(false, std::memory_order_release);
  if (latency != GetLatency())
    IPlugProcessor::SetLatency(latency); // wait-free publish for PassThroughBuffers
  OnHostLatencyChanged(latency);
}

bool IPlugAAX::SendMidiMsg(const IMidiMsg& msg)
{
  mMidiOutputQueue.Add(msg);
  return true;
}

void IPlugAAX::ResizeBypassFadeBuffers(int blockSize)
{
  const int nOut = MaxNChannels(ERoute::kOutput);

  mBypassFadeWetBuffers.resize(static_cast<size_t>(nOut));
  mBypassFadeDryBuffers.resize(static_cast<size_t>(nOut));

  for (int ch = 0; ch < nOut; ++ch)
  {
    mBypassFadeWetBuffers[static_cast<size_t>(ch)].Resize(blockSize);
    memset(mBypassFadeWetBuffers[static_cast<size_t>(ch)].Get(), 0, blockSize * sizeof(sample));

    mBypassFadeDryBuffers[static_cast<size_t>(ch)].Resize(blockSize);
    memset(mBypassFadeDryBuffers[static_cast<size_t>(ch)].Get(), 0, blockSize * sizeof(sample));
  }
}

double IPlugAAX::GetInputBufferMaxValue (AAX_SIPlugRenderInfo* pRenderInfo, int nFrames)
{
    if (HasBusLayouts())
    {
      double peak=0.;
      for (int c=0;c<MaxNChannels(kInput);++c) if (IsChannelConnected(kInput,c))
        for (int f=0;f<nFrames;++f) peak=std::fmax(peak,std::fabs(GetScratchData(kInput)[c][f]));
      return peak;
    }
    int i, n = NChannelsConnected(ERoute::kInput);
    
    double mMax = 0.0;
    float** ppInChannel = pRenderInfo->mAudioInputs; //mChannelData[ERoute::kInput].GetList();
    
    for (i = 0; i < n; ++i, ++ppInChannel)
    {
        float* pInChannel = *ppInChannel;
        float* pSrc = pInChannel;
        for (int j = 0; j < nFrames; ++j, ++pSrc)
        {
            mMax = fmax(fabs(*pSrc),mMax);
        }
    }
    return mMax;
};

double IPlugAAX::GetOutputBufferMaxValue (AAX_SIPlugRenderInfo* pRenderInfo, int nFrames)
{
    if (HasBusLayouts())
    {
      double peak=0.;
      for (int c=0;c<MaxNChannels(kOutput);++c) if (IsChannelConnected(kOutput,c))
        for (int f=0;f<nFrames;++f) peak=std::fmax(peak,std::fabs(mBusLayoutOutputPointers[c][f]));
      return peak;
    }
    int i, n = NChannelsConnected(ERoute::kOutput);

    double mMax = 0.0;
    float** ppOutChannel = pRenderInfo->mAudioOutputs; //mChannelData[ERoute::kOutput].GetList();
    
    for (i = 0; i < n; ++i, ++ppOutChannel)
    {
        float* pOutChannel = *ppOutChannel;
        if (true) //pOutChannel->mConnected)
        {
            float* pSrc = pOutChannel;
            for (int j = 0; j < nFrames; ++j, ++pSrc)
            {
                mMax = fmax(fabs(*pSrc),mMax);
            }
        }
    }
    return mMax;
};
