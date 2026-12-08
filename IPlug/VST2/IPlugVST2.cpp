/*
 ==============================================================================
 
 This file is part of the iPlug 2 library. Copyright (C) the iPlug 2 developers. 
 
 See LICENSE.txt for  more info.
 
 ==============================================================================
*/

#include <cstdio>
#include <limits>
#include "IPlugVST2.h"
#include "IPlugPluginBase.h"

using namespace iplug;

static const int VST_VERSION = 2400;

static int VSTSpkrArrType(int nchan)
{
  if (!nchan) return kSpeakerArrEmpty;
  if (nchan == 1) return kSpeakerArrMono;
  if (nchan == 2) return kSpeakerArrStereo;
  return kSpeakerArrUserDefined;
}

static bool VST2Speaker(SpeakerPosition p, VstInt32& result)
{
  switch (p) { case SpeakerPosition::Mono: result=kSpeakerM; return true; case SpeakerPosition::L: result=kSpeakerL; return true; case SpeakerPosition::R: result=kSpeakerR; return true; case SpeakerPosition::C: result=kSpeakerC; return true; case SpeakerPosition::LFE: result=kSpeakerLfe; return true; case SpeakerPosition::Ls: result=kSpeakerLs; return true; case SpeakerPosition::Rs: result=kSpeakerRs; return true; case SpeakerPosition::Lc: result=kSpeakerLc; return true; case SpeakerPosition::Rc: result=kSpeakerRc; return true; case SpeakerPosition::Cs: result=kSpeakerCs; return true; case SpeakerPosition::Sl: result=kSpeakerSl; return true; case SpeakerPosition::Sr: result=kSpeakerSr; return true; case SpeakerPosition::Tfl: result=kSpeakerTfl; return true; case SpeakerPosition::Tfc: result=kSpeakerTfc; return true; case SpeakerPosition::Tfr: result=kSpeakerTfr; return true; case SpeakerPosition::Trl: result=kSpeakerTrl; return true; case SpeakerPosition::Trc: result=kSpeakerTrc; return true; case SpeakerPosition::Trr: result=kSpeakerTrr; return true; default: return false; }
}
static bool VST2Arrangement(const BusLayout& layout, VstSpeakerArrangement& arrangement)
{
  if (layout.NChannels()>8 || layout.kind==LayoutKind::Ambisonic || layout.kind==LayoutKind::NativeUnknown || layout.kind==LayoutKind::Unspecified) return false;
  memset(&arrangement,0,sizeof(arrangement)); arrangement.numChannels=static_cast<VstInt32>(layout.NChannels()); arrangement.type=kSpeakerArrUserDefined;
  for (size_t i=0;i<layout.channels.size();++i)
  {
    const auto& ch=layout.channels[i];
    if (ch.nativeAPI!=LayoutAPI::None || ch.native || ch.coordinateFlags ||
        ch.coordinates[0]!=0.f || ch.coordinates[1]!=0.f || ch.coordinates[2]!=0.f ||
        ch.component!=(layout.kind==LayoutKind::Discrete ? i : 0)) return false;
  }
  if (layout.kind==LayoutKind::Discrete) { for (int i=0;i<arrangement.numChannels;++i) arrangement.speakers[i].type=kSpeakerUndefined; return true; }
  if (layout.kind!=LayoutKind::Speakers) return false;
  for (int i=0;i<arrangement.numChannels;++i) if (!VST2Speaker(layout.channels[i].speaker,arrangement.speakers[i].type)) return false;
  return true;
}

static bool VST2FromArrangement(const VstSpeakerArrangement& arrangement, BusLayout& layout)
{
  if (arrangement.numChannels<0 || arrangement.numChannels>8) return false;
  bool allUndefined=true;
  for (int i=0;i<arrangement.numChannels;++i) if (arrangement.speakers[i].type!=kSpeakerUndefined) allUndefined=false;
  if (allUndefined && arrangement.type==kSpeakerArrUserDefined) { layout=BusLayout::Discrete(static_cast<uint32_t>(arrangement.numChannels)); return true; }
  layout=BusLayout(); layout.kind=LayoutKind::Speakers; layout.channels.resize(static_cast<size_t>(arrangement.numChannels));
  for (int i=0;i<arrangement.numChannels;++i) { SpeakerPosition p=SpeakerPosition::Unknown; switch(arrangement.speakers[i].type) { case kSpeakerM:p=SpeakerPosition::Mono;break; case kSpeakerL:p=SpeakerPosition::L;break; case kSpeakerR:p=SpeakerPosition::R;break; case kSpeakerC:p=SpeakerPosition::C;break; case kSpeakerLfe:p=SpeakerPosition::LFE;break; case kSpeakerLs:p=SpeakerPosition::Ls;break; case kSpeakerRs:p=SpeakerPosition::Rs;break; case kSpeakerLc:p=SpeakerPosition::Lc;break; case kSpeakerRc:p=SpeakerPosition::Rc;break; case kSpeakerCs:p=SpeakerPosition::Cs;break; case kSpeakerSl:p=SpeakerPosition::Sl;break; case kSpeakerSr:p=SpeakerPosition::Sr;break; case kSpeakerTfl:p=SpeakerPosition::Tfl;break; case kSpeakerTfc:p=SpeakerPosition::Tfc;break; case kSpeakerTfr:p=SpeakerPosition::Tfr;break; case kSpeakerTrl:p=SpeakerPosition::Trl;break; case kSpeakerTrc:p=SpeakerPosition::Trc;break; case kSpeakerTrr:p=SpeakerPosition::Trr;break; default:return false; } layout.channels[i].speaker=p; }
  return true;
}

static int AsciiToVK(int ascii)
{
#ifdef OS_WIN
  HKL layout = GetKeyboardLayout(0);
  return VkKeyScanExA((CHAR)ascii, layout);
#else
  // Numbers and uppercase alpha chars map directly to VK
  if ((ascii >= 0x30 && ascii <= 0x39) || (ascii >= 0x41 && ascii <= 0x5A))
  {
    return ascii;
  }

  // Lowercase alpha chars map to VK but need shifting
  if (ascii >= 0x61 && ascii <= 0x7A)
  {
    return ascii - 0x20;
  }

  return kVK_NONE;
#endif
}

static int VSTKeyCodeToVK(int code, int ascii)
{
  // If the keycode provided by the host is 0, we can still calculate the VK from the ascii value
  // NOTE: VKEY_EQUALS Doesn't seem to map to a Windows VK, so get the VK from the ascii char instead
  if (code == 0 || code == VKEY_EQUALS)
  {
    return AsciiToVK(ascii);
  }

  switch (code)
  {
    case VKEY_BACK: return kVK_BACK;
    case VKEY_TAB: return kVK_TAB;
    case VKEY_CLEAR: return kVK_CLEAR;
    case VKEY_RETURN: return kVK_RETURN;
    case VKEY_PAUSE: return kVK_PAUSE;
    case VKEY_ESCAPE: return kVK_ESCAPE;
    case VKEY_SPACE: return kVK_SPACE;
    case VKEY_NEXT: return kVK_NEXT;
    case VKEY_END: return kVK_END;
    case VKEY_HOME: return kVK_HOME;
    case VKEY_LEFT: return kVK_LEFT;
    case VKEY_UP: return kVK_UP;
    case VKEY_RIGHT: return kVK_RIGHT;
    case VKEY_DOWN: return kVK_DOWN;
    case VKEY_PAGEUP: return kVK_PRIOR;
    case VKEY_PAGEDOWN: return kVK_NEXT;
    case VKEY_SELECT: return kVK_SELECT;
    case VKEY_PRINT: return kVK_PRINT;
    case VKEY_ENTER: return kVK_RETURN;
    case VKEY_SNAPSHOT: return kVK_SNAPSHOT;
    case VKEY_INSERT: return kVK_INSERT;
    case VKEY_DELETE: return kVK_DELETE;
    case VKEY_HELP: return kVK_HELP;
    case VKEY_NUMPAD0: return kVK_NUMPAD0;
    case VKEY_NUMPAD1: return kVK_NUMPAD1;
    case VKEY_NUMPAD2: return kVK_NUMPAD2;
    case VKEY_NUMPAD3: return kVK_NUMPAD3;
    case VKEY_NUMPAD4: return kVK_NUMPAD4;
    case VKEY_NUMPAD5: return kVK_NUMPAD5;
    case VKEY_NUMPAD6: return kVK_NUMPAD6;
    case VKEY_NUMPAD7: return kVK_NUMPAD7;
    case VKEY_NUMPAD8: return kVK_NUMPAD8;
    case VKEY_NUMPAD9: return kVK_NUMPAD9;
    case VKEY_MULTIPLY: return kVK_MULTIPLY;
    case VKEY_ADD: return kVK_ADD;
    case VKEY_SEPARATOR: return kVK_SEPARATOR;
    case VKEY_SUBTRACT: return kVK_SUBTRACT;
    case VKEY_DECIMAL: return kVK_DECIMAL;
    case VKEY_DIVIDE: return kVK_DIVIDE;
    case VKEY_F1: return kVK_F1;
    case VKEY_F2: return kVK_F2;
    case VKEY_F3: return kVK_F3;
    case VKEY_F4: return kVK_F4;
    case VKEY_F5: return kVK_F5;
    case VKEY_F6: return kVK_F6;
    case VKEY_F7: return kVK_F7;
    case VKEY_F8: return kVK_F8;
    case VKEY_F9: return kVK_F9;
    case VKEY_F10: return kVK_F10;
    case VKEY_F11: return kVK_F11;
    case VKEY_F12: return kVK_F12;
    case VKEY_NUMLOCK: return kVK_NUMLOCK;
    case VKEY_SCROLL: return kVK_SCROLL;
    case VKEY_SHIFT: return kVK_SHIFT;
    case VKEY_CONTROL: return kVK_CONTROL;
    case VKEY_ALT: return kVK_MENU;
    case VKEY_EQUALS: return kVK_NONE;
  }

  return kVK_NONE;
}

IPlugVST2::IPlugVST2(const InstanceInfo& info, const Config& config)
  : IPlugAPIBase(config, kAPIVST2)
  , IPlugProcessor(config, kAPIVST2)
  , mHostCallback(info.mVSTHostCallback)
{
  Trace(TRACELOC, "%s", config.pluginName);

  mHasVSTExtensions = VSTEXT_NONE;

  int nInputs = MaxNChannels(ERoute::kInput), nOutputs = MaxNChannels(ERoute::kOutput);
  if (HasBusLayouts())
  {
    nInputs=nOutputs=0;
    const auto* c=BusLayoutsValid() ? GetBusLayoutPolicy()->Find(GetBusLayoutPolicy()->defaultID) : nullptr;
    VstSpeakerArrangement in{},out{};
    if (c && c->buses[0].size()<=1 && c->buses[1].size()<=1 &&
        (c->buses[0].empty() || (c->buses[0][0].active && VST2Arrangement(c->buses[0][0].layout,in))) &&
        (c->buses[1].empty() || (c->buses[1][0].active && VST2Arrangement(c->buses[1][0].layout,out))))
    {nInputs=in.numChannels;nOutputs=out.numChannels;}
  }

  memset(&mAEffect, 0, sizeof(AEffect));
  mAEffect.object = this;
  mAEffect.magic = kEffectMagic;
  mAEffect.dispatcher = VSTDispatcher;
  mAEffect.getParameter = VSTGetParameter;
  mAEffect.setParameter = VSTSetParameter;
  mAEffect.numPrograms = config.nPresets;
  mAEffect.numParams = config.nParams;
  mAEffect.numInputs = nInputs;
  mAEffect.numOutputs = nOutputs;
  mAEffect.uniqueID = config.uniqueID;
  mAEffect.version = GetPluginVersion(true);
  mAEffect.__ioRatioDeprecated = 1.0f;
  mAEffect.__processDeprecated = VSTProcess;
  mAEffect.processReplacing = VSTProcessReplacing;
  mAEffect.processDoubleReplacing = VSTProcessDoubleReplacing;
  mAEffect.initialDelay = config.latency;
  mAEffect.flags = effFlagsCanReplacing | effFlagsCanDoubleReplacing;

  if (config.plugDoesChunks) { mAEffect.flags |= effFlagsProgramChunks; }
  if (LegalIO(1, -1)) { mAEffect.flags |= __effFlagsCanMonoDeprecated; }
  if (config.plugType == EIPlugPluginType::kInstrument) { mAEffect.flags |= effFlagsIsSynth; }

  memset(&mEditRect, 0, sizeof(ERect));
  memset(&mInputSpkrArr, 0, sizeof(VstSpeakerArrangement));
  memset(&mOutputSpkrArr, 0, sizeof(VstSpeakerArrangement));
  mInputSpkrArr.numChannels = nInputs;
  mOutputSpkrArr.numChannels = nOutputs;
  mInputSpkrArr.type = VSTSpkrArrType(nInputs);
  mOutputSpkrArr.type = VSTSpkrArrType(nOutputs);

  // Default everything to connected, then disconnect pins if the host says to.
  if (!HasBusLayouts())
  {
    SetChannelConnections(ERoute::kInput, 0, nInputs, true);
    SetChannelConnections(ERoute::kOutput, 0, nOutputs, true);
  }

  SetBlockSize(DEFAULT_BLOCK_SIZE);

  if (config.plugHasUI)
  {
    mAEffect.flags |= effFlagsHasEditor;
    UpdateEditRect();
  }
  
  CreateTimer();
}

void IPlugVST2::BeginInformHostOfParamChange(int idx)
{
  mHostCallback(&mAEffect, audioMasterBeginEdit, idx, 0, 0, 0.0f);
}

void IPlugVST2::InformHostOfParamChange(int idx, double normalizedValue)
{
  mHostCallback(&mAEffect, audioMasterAutomate, idx, 0, 0, (float) normalizedValue);
}

void IPlugVST2::EndInformHostOfParamChange(int idx)
{
  mHostCallback(&mAEffect, audioMasterEndEdit, idx, 0, 0, 0.0f);
}

void IPlugVST2::InformHostOfPresetChange()
{
  mHostCallback(&mAEffect, audioMasterUpdateDisplay, 0, 0, 0, 0.0f);
}

void IPlugVST2::InformHostOfParameterDetailsChange()
{
  // VST2 hosts re-query parameter names/labels/displays when told to update their display
  mHostCallback(&mAEffect, audioMasterUpdateDisplay, 0, 0, 0, 0.0f);
}

bool IPlugVST2::EditorResize(int viewWidth, int viewHeight)
{
  bool resized = false;

  if (HasUI())
  {
    if (viewWidth != GetEditorWidth() || viewHeight != GetEditorHeight())
    {
      SetEditorSize(viewWidth, viewHeight);
      UpdateEditRect();
  
      resized = mHostCallback(&mAEffect, audioMasterSizeWindow, viewWidth, viewHeight, 0, 0.f);
    }
  }

  return resized;
}

void IPlugVST2::UpdateEditRect()
{
  mEditRect.left = mEditRect.top = 0;
  mEditRect.right = GetEditorWidth();
  mEditRect.bottom = GetEditorHeight();
}

void IPlugVST2::SetLatency(int samples)
{
  if (samples == GetLatency() && samples == mAEffect.initialDelay)
    return; // unchanged: no audioMasterIOChanged

  mAEffect.initialDelay = samples;
  IPlugProcessor::SetLatency(samples);
  mHostCallback(&mAEffect, audioMasterIOChanged, 0, 0, 0, 0.0f);
  OnHostLatencyChanged(GetLatency());
}

bool IPlugVST2::SendVSTEvent(VstEvent& event)
{
  // It would be more efficient to bundle these and send at the end of a processed block,
  // but that would require writing OnBlockEnd and making sure it always gets called,
  // and who cares anyway, midi events aren't that dense.
  VstEvents events;
  memset(&events, 0, sizeof(VstEvents));
  events.numEvents = 1;
  events.events[0] = &event;
  return (mHostCallback(&mAEffect, audioMasterProcessEvents, 0, 0, &events, 0.0f) == 1);
}

bool IPlugVST2::SendMidiMsg(const IMidiMsg& msg)
{
  VstMidiEvent midiEvent;
  memset(&midiEvent, 0, sizeof(VstMidiEvent));

  midiEvent.type = kVstMidiType;
  midiEvent.byteSize = sizeof(VstMidiEvent);  // Should this be smaller?
  midiEvent.deltaFrames = msg.mOffset;
  midiEvent.midiData[0] = msg.mStatus;
  midiEvent.midiData[1] = msg.mData1;
  midiEvent.midiData[2] = msg.mData2;

  return SendVSTEvent((VstEvent&) midiEvent);
}

bool IPlugVST2::SendSysEx(const ISysEx& msg)
{
  VstMidiSysexEvent sysexEvent;
  memset(&sysexEvent, 0, sizeof(VstMidiSysexEvent));

  sysexEvent.type = kVstSysExType;
  sysexEvent.byteSize = sizeof(VstMidiSysexEvent);
  sysexEvent.deltaFrames = msg.mOffset;
  sysexEvent.dumpBytes = msg.mSize;
  sysexEvent.sysexDump = (char*) msg.mData;

  return SendVSTEvent((VstEvent&) sysexEvent);
}

void IPlugVST2::HostSpecificInit()
{
  // Opt-in ports are fixed by their declared policy, not reserved capacity.
  if (HasBusLayouts()) return;
  switch (GetHost())
  {
    case kHostAudition:
    case kHostOrion:
    case kHostForte:
    case kHostSAWStudio:
      LimitToStereoIO(); //TODO:  is this still necessary?
      break;
    default:
      break;
  }

  // This won't always solve a picky host problem -- for example Forte
  // looks at mAEffect IO count before identifying itself.
  mAEffect.numInputs = mInputSpkrArr.numChannels = MaxNChannels(ERoute::kInput);
  mAEffect.numOutputs = mOutputSpkrArr.numChannels = MaxNChannels(ERoute::kOutput);
}

VstIntPtr VSTCALLBACK IPlugVST2::VSTDispatcher(AEffect *pEffect, VstInt32 opCode, VstInt32 idx, VstIntPtr value, void *ptr, float opt)
{
  // VSTDispatcher is an IPlugVST class member, we can access anything in IPlugVST from here.
  IPlugVST2* _this = (IPlugVST2*) pEffect->object;
  if (!_this)
  {
    return 0;
  }

  // Handle a couple of opcodes here to make debugging easier.
//  switch (opCode)
//  {
//    case effEditIdle:
//    case __effIdleDeprecated:
//    #ifdef USE_IDLE_CALLS
//    _this->OnIdle();
//    #endif
//    return 0;
//  }

  Trace(TRACELOC, "%d(%s):%d:%d", opCode, VSTOpcodeStr(opCode), idx, (int) value);

  switch (opCode)
  {
    case effOpen:
    {
      if (_this->GetHost() == kHostUninit)
      {
        char productStr[256];
        productStr[0] = '\0';
        int version = 0;
        _this->mHostCallback(&_this->mAEffect, audioMasterGetProductString, 0, 0, productStr, 0.0f);
        
        if (CStringHasContents(productStr))
        {
          int decVer = (int) _this->mHostCallback(&_this->mAEffect, audioMasterGetVendorVersion, 0, 0, 0, 0.0f);
          int ver = decVer / 10000;
          int rmaj = (decVer - 10000 * ver) / 100;
          int rmin = (decVer - 10000 * ver - 100 * rmaj);
          version = (ver << 16) + (rmaj << 8) + rmin;
        }
        
        _this->SetHost(productStr, version);
      }
      if (_this->HasBusLayouts())
      {
        const auto* policy=_this->GetBusLayoutPolicy(); const auto* layout=policy ? policy->Find(policy->defaultID) : nullptr;
        VstSpeakerArrangement in {}, out {};
        if (!layout || layout->buses[kInput].size()>1 || layout->buses[kOutput].size()>1 ||
            (layout->buses[kInput].size() && (!layout->buses[kInput][0].active || !VST2Arrangement(layout->buses[kInput][0].layout,in))) ||
            (layout->buses[kOutput].size() && (!layout->buses[kOutput][0].active || !VST2Arrangement(layout->buses[kOutput][0].layout,out))) || ! _this->CommitBusLayout(*layout)) return 0;
        _this->mInputSpkrArr=in; _this->mOutputSpkrArr=out; _this->mAEffect.numInputs=in.numChannels; _this->mAEffect.numOutputs=out.numChannels;
      }
      _this->OnParamReset(kReset);
      return 0;
    }
    case effClose:
    {
      delete _this;
      return 0;
    }
    case effGetParamLabel:
    {
      if (idx >= 0 && idx < _this->NParams())
      {
        ENTER_PARAMS_MUTEX_STATIC
        strcpy((char*) ptr, _this->GetParam(idx)->GetLabel());
        LEAVE_PARAMS_MUTEX_STATIC
      }
      return 0;
    }
    case effGetParamDisplay:
    {
      if (idx >= 0 && idx < _this->NParams())
      {
        ENTER_PARAMS_MUTEX_STATIC
        _this->GetParam(idx)->GetDisplay(_this->mParamDisplayStr);
        LEAVE_PARAMS_MUTEX_STATIC
        strcpy((char*) ptr, _this->mParamDisplayStr.Get());
      }
      return 0;
    }
    case effGetParamName:
    {
      if (idx >= 0 && idx < _this->NParams())
      {
        ENTER_PARAMS_MUTEX_STATIC
        strcpy((char*) ptr, _this->GetParam(idx)->GetName());
        LEAVE_PARAMS_MUTEX_STATIC
      }
      return 0;
    }
    case effGetParameterProperties:
    {
      if (idx >= 0 && idx < _this->NParams())
      {
        VstParameterProperties* props = (VstParameterProperties*) ptr;

        ENTER_PARAMS_MUTEX_STATIC
        IParam* pParam = _this->GetParam(idx);
        switch (pParam->Type())
        {
          case IParam::kTypeInt:
          case IParam::kTypeEnum:
            props->flags = kVstParameterUsesIntStep | kVstParameterUsesIntegerMinMax;
            props->minInteger = (int) pParam->GetMin();
            props->maxInteger = (int) pParam->GetMax();
            props->stepInteger = props->largeStepInteger = 1;
            break;
          case IParam::kTypeBool:
            props->flags = kVstParameterIsSwitch;
            break;
          case IParam::kTypeDouble:
          default:
            props->flags = kVstParameterUsesFloatStep;
            props->largeStepFloat = props->smallStepFloat = props->stepFloat = (float) pParam->GetStep();
            break;
        }

        strcpy(props->label, pParam->GetLabel());
        LEAVE_PARAMS_MUTEX_STATIC

        return 1;
      }
      return 0;
    }
    case effString2Parameter:
    {
      if (idx >= 0 && idx < _this->NParams())
      {
        if (ptr)
        {
          ENTER_PARAMS_MUTEX_STATIC
          IParam* pParam = _this->GetParam(idx);
          const double v = pParam->StringToValue((const char *)ptr);
          pParam->Set(v);
          _this->SendParameterValueFromAPI(idx, v, false);
          _this->OnParamChange(idx, kHost);
          LEAVE_PARAMS_MUTEX_STATIC
        }
        return 1;
      }
      return 0;
    }
    case effSetSampleRate:
    {
      _this->SetSampleRate(opt);
      _this->OnReset();
      return 0;
    }
    case effSetBlockSize:
    {
      _this->SetBlockSize((int) value);
      _this->OnReset();
      return 0;
    }
    case effMainsChanged:
    {
      if (_this->HasBusLayouts())
      {
        if (value && !_this->GetActiveBusLayoutConfiguration()) return 0;
        _this->mBusLayoutActivated=value!=0;
      }
      if (!value)
      {
        _this->OnActivate(false);
        _this->OnReset();
      }
      else
      {
        _this->OnActivate(true);
      }
      return 0;
    }
    case effEditGetRect:
    {
      if (ptr && _this->HasUI())
      {
        _this->UpdateEditRect();
        *(ERect**) ptr = &(_this->mEditRect);
        return 1;
      }
      ptr = 0;
      return 0;
    }
    case effEditOpen:
    {
#if defined OS_WIN || defined ARCH_64BIT
      if (_this->OpenWindow(ptr))
      {
        return 1;
      }
#else   // OSX 32 bit, check if we are in a Cocoa VST host, otherwise tough luck
      bool iscocoa = (_this->mHasVSTExtensions&VSTEXT_COCOA);
      if (iscocoa && _this->OpenWindow(ptr))
      {
        return 1; // cocoa supported open cocoa
      }
#endif
      return 0;
    }
    case effEditClose:
    {
      if (_this->HasUI())
      {
        _this->CloseWindow();
        return 1;
      }
      return 0;
    }
    case __effIdentifyDeprecated:
    {
      return 'NvEf';  // Random deprecated magic.
    }
    case effGetChunk:
    {
      uint8_t** ppData = (uint8_t**) ptr;
      if (ppData)
      {
        bool isBank = (!idx);
        IByteChunk& chunk = (isBank ? _this->mBankState : _this->mState);
        IByteChunk::InitChunkWithIPlugVer(chunk);
        bool savedOK = true;

        if (isBank)
        {
          _this->ModifyCurrentPreset();
          savedOK = static_cast<IPluginBase*>(_this)->SerializePresets(chunk);
        }
        else
        {
          savedOK = _this->SerializeState(chunk);
        }

        if (savedOK && chunk.Size())
        {
          *ppData = chunk.GetData();
          return chunk.Size();
        }
      }
      return 0;
    }
    case effSetChunk:
    {
      if (ptr && value >= 0 && value <= std::numeric_limits<int>::max())
      {
        bool isBank = (!idx);
        IByteChunk& chunk = (isBank ? _this->mBankState : _this->mState);
        chunk.Clear();
        if (value > 0 && chunk.PutBytes(ptr, static_cast<int>(value)) < 0)
          return 0;
        int pos = 0;
        int iplugVer = IByteChunk::GetIPlugVerFromChunk(chunk, pos);
        isBank &= (iplugVer >= 0x010000);

        const bool transactional = _this->RestoresStateTransactionally();
        if (isBank)
        {
          // Transactional plug-ins validate the whole bank before changing any
          // preset (IPluginBase::UnserializePresets()); it must end the chunk.
          if (transactional && _this->ValidatePresets(chunk, pos) != chunk.Size())
            return 0;
          pos = static_cast<IPluginBase*>(_this)->UnserializePresets(chunk, pos);
        }
        else
        {
          // A transactional program chunk must be exactly one valid state; a
          // rejected one leaves the parameters and the current preset unchanged.
          if (transactional && _this->ValidateState(chunk, pos) != chunk.Size())
            return 0;
          pos = _this->UnserializeState(chunk, pos);
          if (!transactional || pos >= 0)
            _this->ModifyCurrentPreset();
        }

        if (pos >= 0)
        {
          _this->OnRestoreState();
          return 1;
        }
      }
      return 0;
    }
    case effProcessEvents:
    {
      VstEvents* pEvents = (VstEvents*) ptr;
      if (pEvents)
      {
        for (int i = 0; i < pEvents->numEvents; ++i)
        {
          VstEvent* pEvent = pEvents->events[i];
          if (pEvent)
          {
            if (pEvent->type == kVstMidiType)
            {
              VstMidiEvent* pME = (VstMidiEvent*) pEvent;
              IMidiMsg msg(pME->deltaFrames, pME->midiData[0], pME->midiData[1], pME->midiData[2]);
              _this->ProcessMidiMsg(msg);
              _this->mMidiMsgsFromProcessor.Push(msg);

              //#ifdef TRACER_BUILD
              //  msg.LogMsg();
              //#endif
            }
            else if (pEvent->type == kVstSysExType)
            {
              VstMidiSysexEvent* pSE = (VstMidiSysexEvent*) pEvent;
              ISysEx sysex(pSE->deltaFrames, (const uint8_t*)pSE->sysexDump, pSE->dumpBytes);
              _this->ProcessSysEx(sysex);
            }
          }
        }
        return 1;
      }
      return 0;
    }
    case effCanBeAutomated:
    {
      if (idx >= 0 && idx < _this->NParams())
      {
        return _this->GetParam(idx)->GetCanAutomate();
      }
    }
    case effGetInputProperties:
    {
      if (ptr && idx >= 0 && idx < _this->MaxNChannels(ERoute::kInput))
      {
        VstPinProperties* pp = (VstPinProperties*) ptr;
        pp->flags = kVstPinIsActive;

        if (!(idx%2) && idx < _this->MaxNChannels(ERoute::kInput)-1)
          pp->flags |= kVstPinIsStereo;

        if (_this->GetChannelLabel(ERoute::kInput, idx).GetLength())
          sprintf(pp->label, "%s", _this->GetChannelLabel(ERoute::kInput, idx).Get());
        else
          sprintf(pp->label, "Input %d", idx + 1);

        return 1;
      }
      return 0;
    }
    case effGetOutputProperties:
    {
      if (ptr && idx >= 0 && idx < _this->MaxNChannels(ERoute::kOutput))
      {
        VstPinProperties* pp = (VstPinProperties*) ptr;
        pp->flags = kVstPinIsActive;

        if (!(idx%2) && idx < _this->MaxNChannels(ERoute::kOutput)-1)
          pp->flags |= kVstPinIsStereo;

        if (_this->GetChannelLabel(ERoute::kOutput, idx).GetLength())
          sprintf(pp->label, "%s", _this->GetChannelLabel(ERoute::kOutput, idx).Get());
        else
          sprintf(pp->label, "Output %d", idx + 1);

        return 1;
      }
      return 0;
    }
    case effGetPlugCategory:
    {
      if (_this->IsInstrument()) return kPlugCategSynth;
      return kPlugCategEffect;
    }
    case effProcessVarIo:
    {
      // VstVariableIo* pIO = (VstVariableIo*) ptr; // For offline processing (of audio files?)
      return 0;
    }
    case effSetSpeakerArrangement:
    {
      VstSpeakerArrangement* pInputArr = (VstSpeakerArrangement*) value;
      VstSpeakerArrangement* pOutputArr = (VstSpeakerArrangement*) ptr;

      if (_this->HasBusLayouts())
      {
        const auto* active=_this->GetActiveBusLayoutConfiguration();
        if (_this->mBusLayoutActivated || !active || active->buses[kInput].size()>1 || active->buses[kOutput].size()>1 ||
            (pInputArr && (active->buses[kInput].empty() || pInputArr->numChannels != _this->mAEffect.numInputs)) ||
            (pOutputArr && (active->buses[kOutput].empty() || pOutputArr->numChannels != _this->mAEffect.numOutputs))) return 0;
        auto candidate=*active; VstSpeakerArrangement inputCandidate=_this->mInputSpkrArr, outputCandidate=_this->mOutputSpkrArr;
        if (pInputArr && (!VST2FromArrangement(*pInputArr,candidate.buses[kInput][0].layout) || !VST2Arrangement(candidate.buses[kInput][0].layout,inputCandidate))) return 0;
        if (pOutputArr && (!VST2FromArrangement(*pOutputArr,candidate.buses[kOutput][0].layout) || !VST2Arrangement(candidate.buses[kOutput][0].layout,outputCandidate))) return 0;
        if (!_this->CanApplyBusLayout(candidate) || !_this->CommitBusLayout(candidate)) return 0;
        _this->mInputSpkrArr=inputCandidate; _this->mOutputSpkrArr=outputCandidate;
        return 1;
      }
      if (pInputArr)
      {
        int n = pInputArr->numChannels;

        // For a mono-in plug-in in Reaper reject effSetSpeakerArrangement passed due to wantsChannelCountNotifications
        if (n > _this->mAEffect.numInputs)
          return 0;

        _this->SetChannelConnections(ERoute::kInput, 0, n, true);
        _this->SetChannelConnections(ERoute::kInput, n, _this->MaxNChannels(ERoute::kInput) - n, false);
      }
      if (pOutputArr)
      {
        int n = pOutputArr->numChannels;

        // For a mono-out plug-in in Reaper reject effSetSpeakerArrangement passed due to wantsChannelCountNotifications
        if (n > _this->mAEffect.numOutputs)
          return 0;

        _this->SetChannelConnections(ERoute::kOutput, 0, n, true);
        _this->SetChannelConnections(ERoute::kOutput, n, _this->MaxNChannels(ERoute::kOutput) - n, false);
      }
      return 1;
    }
    case effGetSpeakerArrangement:
    {
      VstSpeakerArrangement** ppInputArr = (VstSpeakerArrangement**) value;
      VstSpeakerArrangement** ppOutputArr = (VstSpeakerArrangement**) ptr;
      if (ppInputArr)
      {
        *ppInputArr = &(_this->mInputSpkrArr);
      }
      if (ppOutputArr)
      {
        *ppOutputArr = &(_this->mOutputSpkrArr);
      }
      return 1;
    }
    case effGetEffectName:
    {
      if (ptr)
      {
        strcpy((char*) ptr, _this->GetPluginName());
        return 1;
      }
      return 0;
    }
    case effGetProductString:
    {
      if (ptr)
      {
        strcpy((char*) ptr, _this->GetProductName());
        return 1;
      }
      return 0;
    }
    case effGetVendorString:
    {
      if (ptr)
      {
        strcpy((char*) ptr, _this->GetMfrName());
        return 1;
      }
      return 0;
    }
    case effGetVendorVersion:
    {
      return _this->GetPluginVersion(true);
    }
    case effCanDo:
    {
      if (ptr)
      {
        Trace(TRACELOC, "VSTCanDo(%s)", (char*) ptr);
        if (!strcmp((char*) ptr, "receiveVstTimeInfo"))
        {
          return 1;
        }
        if (_this->DoesMIDIIn())
        {
          if (!strcmp((char*) ptr, "receiveVstEvents") ||
              !strcmp((char*) ptr, "receiveVstMidiEvent"))
          {
            return 1;
          }
        }
        if (_this->DoesMIDIOut())
        {
          if (!strcmp((char*) ptr, "sendVstEvents") ||
              !strcmp((char*) ptr, "sendVstMidiEvent"))
          {
            return 1;
          }
        }
        // Support Reaper VST extensions: http://www.reaper.fm/sdk/vst/
        if (!strcmp((char*) ptr, "hasCockosExtensions"))
        {
          _this->mHasVSTExtensions |= VSTEXT_COCKOS;
          return 0xbeef0000;
        }

        if (!strcmp((char*) ptr, "hasCockosViewAsConfig"))
        {
          _this->mHasVSTExtensions |= VSTEXT_COCOA;
          return 0xbeef0000;
        }

        if (!strcmp((char*) ptr, "wantsChannelCountNotifications"))
        {
          return 1;
        }

        if (!strcmp((char*)ptr, "MPE"))
        {
          return _this->DoesMPE() ? 1 : 0;
        }

        // Soft bypass: the host keeps calling process while bypassed.
        if (!strcmp((char*)ptr, "bypass") && _this->HandlesHostBypassInternally())
        {
          return 1;
        }
        
        return _this->VSTCanDo((char *) ptr);
      }
      return 0;
    }
    case effGetTailSize:
    {
      int tailSize = _this->GetTailSize();
      return _this->GetTailIsInfinite() ? std::numeric_limits<int>::max() : (tailSize ? std::min(2, tailSize) : 1);
    }
    case effVendorSpecific:
    {
      switch (idx)
      {
          // Mouse wheel
//        case 0x73744341:
//        {
//          if (value == 0x57686565)
//          {
//            IGraphics* pGraphics = _this->GetUI();
//            if (pGraphics) {
//              return pGraphics->ProcessMouseWheel(opt);
//            }
//          }
//          break;
//        }
          // Support Reaper VST extensions: http://www.reaper.fm/sdk/vst/
        case effGetParamDisplay:
        {
          if (ptr)
          {
            if (value >= 0 && value < _this->NParams())
            {
              _this->GetParam((int) value)->GetDisplay((double) opt, true, _this->mParamDisplayStr);
              strcpy((char*) ptr, _this->mParamDisplayStr.Get());
            }
            return 0xbeef;
          }
          break;
        }
        case effString2Parameter:
        {
          if (ptr && value >= 0 && value < _this->NParams())
          {
            if (*(char*) ptr != '\0')
            {
              IParam* pParam = _this->GetParam((int) value);
              sprintf((char*) ptr, "%.17f", pParam->ToNormalized(pParam->StringToValue((const char*) ptr)));
            }
            return 0xbeef;
          }
          break;
        }
        case kVstParameterUsesIntStep:
        {
          if (value >= 0 && value < _this->NParams())
          {
            IParam* pParam = _this->GetParam((int) value);
            switch (pParam->Type())
            {
              case IParam::kTypeBool:
                return 0xbeef;
              case IParam::kTypeInt:
              case IParam::kTypeEnum:
              {
                double min, max;
                pParam->GetBounds(min, max);
                if (std::fabs(max - min) < 1.5)
                  return 0xbeef;

                break;
              }
              default:
                break;
            }
          }
          break;
        }
      }
      return _this->VSTVendorSpecific(idx, value, ptr, opt);
    }
    case effGetProgram:
    {
      return _this->GetCurrentPresetIdx();
    }
    case effSetProgram:
    {
      if (_this->DoesStateChunks() == false)
      {
        _this->ModifyCurrentPreset(); // TODO: test, something is funny about this http://forum.cockos.com/showpost.php?p=485113&postcount=22
      }
      _this->RestorePreset((int) value);
      return 0;
    }
    case effGetProgramNameIndexed:
    {
      if (!ptr)
        return 0;
      snprintf((char*) ptr, kVstMaxProgNameLen, "%s", _this->GetPresetName(idx));
      return (CStringHasContents((char*) ptr) ? 1 : 0);
    }
    case effSetProgramName:
    {
      if (ptr)
      {
        _this->ModifyCurrentPreset((char*) ptr);
        _this->OnPresetsModified();
      }
      return 0;
    }
    case effGetProgramName:
    {
      if (ptr)
      {
        int idx = _this->GetCurrentPresetIdx();
        snprintf((char*) ptr, kVstMaxProgNameLen, "%s", _this->GetPresetName(idx));
      }
      return 0;
    }
    case effGetMidiKeyName:
    {
      if (ptr)
      {
        MidiKeyName* pMKN = (MidiKeyName*) ptr;
        pMKN->keyName[0] = '\0';
        if (_this->GetMidiNoteText(pMKN->thisKeyNumber, pMKN->keyName))
        {
          return 1;
        }
      }
      return 0;
    }
    case effGetVstVersion:
    {
      return VST_VERSION;
    }
    case effEditKeyDown:
    case effEditKeyUp:
    {
      char str[2];
      str[0] = static_cast<char>(idx);
      str[1] = '\0';
      
      // Workaround for Reaper's funky behaviour
      if (_this->GetHost() == iplug::EHost::kHostReaper && value != VKEY_SPACE)
      {
        return 0;
      }

      int vk = VSTKeyCodeToVK(static_cast<int>(value), idx);
      int modifiers = (int)opt;

      IKeyPress keyPress{ str, static_cast<int>(vk),
                          static_cast<bool>(modifiers & MODIFIER_SHIFT),
                          static_cast<bool>(modifiers & MODIFIER_CONTROL),
                          static_cast<bool>(modifiers & MODIFIER_ALTERNATE) };

      bool handled;
      if (opCode == effEditKeyDown)
        handled = _this->OnKeyDown(keyPress);
      else
        handled = _this->OnKeyUp(keyPress);

      return handled ? 1 : 0;
    }
    case effSetBypass:
    {
      if (!_this->HandlesHostBypassInternally())
        return 0;

      // The host may send this from any thread, including while another
      // thread processes. Record the state only; the plug-in is notified on
      // the processing thread (see VSTPreProcess()).
      _this->SetBypassed(value != 0);
      return 1;
    }
    case effEndSetProgram:
    case effBeginSetProgram:
    case effGetMidiProgramName:
    case effHasMidiProgramsChanged:
    case effGetMidiProgramCategory:
    case effGetCurrentMidiProgram:
    default:
    {
      return 0;
    }
  }
}

template <class SAMPLETYPE>
bool IPlugVST2::VSTPreProcess(SAMPLETYPE** inputs, SAMPLETYPE** outputs, VstInt32 nFrames)
{
  if (DoesMIDIIn())
    mHostCallback(&mAEffect, __audioMasterWantMidiDeprecated, 0, 0, 0, 0.0f);

  if (HasBusLayouts())
  {
    const auto* layout=GetActiveBusLayoutConfiguration();
    if (!layout || !BeginBusLayoutBlock(nFrames)) return false;
    if (!layout->buses[kInput].empty() && !AttachBusBuffers(ERoute::kInput,0,GetActiveBusChannelCount(ERoute::kInput,0),inputs,nFrames)) return false;
    if (!layout->buses[kOutput].empty() && !AttachBusBuffers(ERoute::kOutput,0,GetActiveBusChannelCount(ERoute::kOutput,0),outputs,nFrames)) return false;
  }
  else
  {
    AttachBuffers(ERoute::kInput, 0, MaxNChannels(ERoute::kInput), inputs, nFrames);
    AttachBuffers(ERoute::kOutput, 0, MaxNChannels(ERoute::kOutput), outputs, nFrames);
  }

  VstTimeInfo* pTI = (VstTimeInfo*) mHostCallback(&mAEffect, audioMasterGetTime, 0, kVstPpqPosValid | kVstTempoValid | kVstBarsValid | kVstCyclePosValid | kVstTimeSigValid, 0, 0);

  ITimeInfo timeInfo;

  if (pTI)
  {
    timeInfo.mSamplePos = pTI->samplePos;

    if ((pTI->flags & kVstPpqPosValid) && pTI->ppqPos >= 0.0) timeInfo.mPPQPos = pTI->ppqPos;
    if ((pTI->flags & kVstTempoValid) && pTI->tempo > 0.0) timeInfo.mTempo = pTI->tempo;
    if ((pTI->flags & kVstBarsValid) && pTI->barStartPos >= 0.0) timeInfo.mLastBar = pTI->barStartPos;
    if ((pTI->flags & kVstCyclePosValid) && pTI->cycleStartPos >= 0.0 && pTI->cycleEndPos >= 0.0)
    {
      timeInfo.mCycleStart = pTI->cycleStartPos;
      timeInfo.mCycleEnd = pTI->cycleEndPos;
    }
    if ((pTI->flags & kVstTimeSigValid) && pTI->timeSigNumerator > 0.0 && pTI->timeSigDenominator > 0.0)
    {
      timeInfo.mNumerator = pTI->timeSigNumerator;
      timeInfo.mDenominator = pTI->timeSigDenominator;
    }
    timeInfo.mTransportIsRunning = pTI->flags & kVstTransportPlaying;
    timeInfo.mTransportLoopEnabled = pTI->flags & kVstTransportCycleActive;
  }

  const bool renderingOffline = mHostCallback(&mAEffect, audioMasterGetCurrentProcessLevel, 0, 0, 0, 0.0f) == kVstProcessLevelOffline;

  SetTimeInfo(timeInfo);
  SetRenderingOffline(renderingOffline);

  // Same contract as AAX: plug-ins that handle bypass internally keep
  // processing and are notified of changes on the processing thread.
  if (HandlesHostBypassInternally())
  {
    const bool bypassed = GetBypassed();
    if (bypassed != mHostBypassNotified)
    {
      mHostBypassNotified = bypassed;
      OnHostBypassChanged(bypassed);
    }
  }

  IMidiMsg msg;

  while (mMidiMsgsFromEditor.Pop(msg))
  {
    ProcessMidiMsg(msg);
  }
  return true;
}

// Deprecated.
void VSTCALLBACK IPlugVST2::VSTProcess(AEffect* pEffect, float** inputs, float** outputs, VstInt32 nFrames)
{
  TRACE
  IPlugVST2* _this = (IPlugVST2*) pEffect->object;
  if (!_this->VSTPreProcess(inputs, outputs, nFrames)) return;
  ENTER_PARAMS_MUTEX_STATIC
  _this->ProcessBuffersAccumulating(nFrames);
  LEAVE_PARAMS_MUTEX_STATIC
  _this->OutputSysexFromEditor();
}

void VSTCALLBACK IPlugVST2::VSTProcessReplacing(AEffect* pEffect, float** inputs, float** outputs, VstInt32 nFrames)
{
  TRACE
  IPlugVST2* _this = (IPlugVST2*) pEffect->object;
  if (!_this->VSTPreProcess(inputs, outputs, nFrames)) return;
  ENTER_PARAMS_MUTEX_STATIC
  _this->ProcessBuffers((float) 0.0f, nFrames);
  LEAVE_PARAMS_MUTEX_STATIC
  _this->OutputSysexFromEditor();
}

void VSTCALLBACK IPlugVST2::VSTProcessDoubleReplacing(AEffect* pEffect, double** inputs, double** outputs, VstInt32 nFrames)
{
  TRACE
  IPlugVST2* _this = (IPlugVST2*) pEffect->object;
  if (!_this->VSTPreProcess(inputs, outputs, nFrames)) return;
  ENTER_PARAMS_MUTEX_STATIC
  _this->ProcessBuffers((double) 0.0, nFrames);
  LEAVE_PARAMS_MUTEX_STATIC
  _this->OutputSysexFromEditor();
}

float VSTCALLBACK IPlugVST2::VSTGetParameter(AEffect *pEffect, VstInt32 idx)
{
  Trace(TRACELOC, "%d", idx);
  IPlugVST2* _this = (IPlugVST2*) pEffect->object;
  if (idx >= 0 && idx < _this->NParams())
  {
    ENTER_PARAMS_MUTEX_STATIC
    const float val = (float) _this->GetParam(idx)->GetNormalized();
    LEAVE_PARAMS_MUTEX_STATIC

    return val;
  }
  return 0.0f;
}

void VSTCALLBACK IPlugVST2::VSTSetParameter(AEffect *pEffect, VstInt32 idx, float value)
{
  Trace(TRACELOC, "%d:%f", idx, value);
  IPlugVST2* _this = (IPlugVST2*) pEffect->object;
  if (idx >= 0 && idx < _this->NParams())
  {
    ENTER_PARAMS_MUTEX_STATIC
    _this->GetParam(idx)->SetNormalized(value);
    _this->SendParameterValueFromAPI(idx, value, true);
    _this->OnParamChange(idx, kHost);
    LEAVE_PARAMS_MUTEX_STATIC
  }
}

void IPlugVST2::OutputSysexFromEditor()
{
  //Output SYSEX from the editor, which has bypassed ProcessSysEx()
  if(mSysExDataFromEditor.ElementsAvailable())
  {
    while (mSysExDataFromEditor.Pop(mSysexBuf))
    {
      ISysEx smsg {mSysexBuf.mOffset, mSysexBuf.mData, mSysexBuf.mSize};
      SendSysEx(smsg);
    }
  }
}
