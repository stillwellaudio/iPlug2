/*
 ==============================================================================
 
 This file is part of the iPlug 2 library. Copyright (C) the iPlug 2 developers.
 
 See LICENSE.txt for  more info.
 
 ==============================================================================
*/

#pragma once

#include "pluginterfaces/base/ibstream.h"
#
#include "IPlugAPIBase.h"
#include "IPlugVST3_Timer.h"
#include "IPlugVST3_Parameter.h"
#include "IPlugVST3_ControllerBase.h"

BEGIN_IPLUG_NAMESPACE

/** Shared VST3 State management code */
struct IPlugVST3State
{
  template <class T>
  static auto ApplySavedBypass(T* pPlug, bool bypassed, int)
    -> decltype(pPlug->RestoreHostBypass(bypassed), void())
  {
    pPlug->RestoreHostBypass(bypassed);
  }

  static void ApplySavedBypass(const void*, bool, ...) {}

  template <class T>
  static bool GetState(T* pPlug, Steinberg::IBStream* pState)
  {
    if (!pState)
      return false;

    IByteChunk chunk;
    
    // TODO: IPlugVer should be in chunk!
    //  IByteChunk::GetIPlugVerFromChunk(chunk)
    
    if (pPlug->SerializeState(chunk))
    {
      /*
       int chunkSize = chunk.Size();
       void* data = (void*) &chunkSize;
       state->write(data, (Steinberg::int32) sizeof(int));*/
      pState->write(chunk.GetData(), chunk.Size());
    }
    else
      return false;
    
    Steinberg::int32 toSaveBypass = pPlug->GetBypassed() ? 1 : 0;
    pState->write(&toSaveBypass, sizeof (Steinberg::int32));
    
    return true;
  };
  
  template <class T>
  static bool SetState(T* pPlug, Steinberg::IBStream* pState)
  {
    TRACE
    
    if (!pState)
      return false;

    IByteChunk chunk;
    
    const int bytesPerBlock = 128;
    char buffer[bytesPerBlock];
    
    while(true)
    {
      Steinberg::int32 bytesRead = 0;
      auto status = pState->read(buffer, (Steinberg::int32) bytesPerBlock, &bytesRead);
      
      if (bytesRead <= 0 || (status != Steinberg::kResultTrue && pPlug->GetHost() != kHostWaveLab))
        break;

      // A count above the request would read past buffer.
      if (bytesRead > bytesPerBlock)
        return false;

      if (chunk.PutBytes(buffer, bytesRead) < 0)
        return false; // allocation failed; the chunk would be incomplete
    }

    if (pPlug->RestoresStateTransactionally())
    {
      // The format envelope is [state][int32 bypass], exactly as GetState()
      // writes it (every iPlug2 VST3 state carries the bypass flag). Validate
      // all of it before publishing anything.
      const int end = pPlug->ValidateState(chunk, 0);
      Steinberg::int32 savedBypass = -1;
      if (end < 0 || chunk.Size() - end != (int) sizeof(Steinberg::int32)
          || chunk.Get(&savedBypass, end) < 0 || (savedBypass != 0 && savedBypass != 1))
        return false;

      if (pPlug->UnserializeState(chunk, 0) != end)
        return false; // ValidateState() and UnserializeState() disagree

      // Restore the processor's bypass with the controller's. The plug-in is
      // notified of the change on the processing thread (see
      // IPlugVST3ProcessorBase::Process()).
      ApplySavedBypass(pPlug, savedBypass != 0, 0);

      IPlugVST3ControllerBase* pController = dynamic_cast<IPlugVST3ControllerBase*>(pPlug);

      if (pController)
        pController->UpdateParams(pPlug, savedBypass);

      pPlug->OnRestoreState();
      return true;
    }

    int pos = pPlug->UnserializeState(chunk,0);
    if (pos < 0)
      return false;
    
    Steinberg::int32 savedBypass = 0;
    
    pState->seek(pos,Steinberg::IBStream::IStreamSeekMode::kIBSeekSet);
    if (pState->read (&savedBypass, sizeof (Steinberg::int32)) != Steinberg::kResultOk) {
      return false;
    }
    
    IPlugVST3ControllerBase* pController = dynamic_cast<IPlugVST3ControllerBase*>(pPlug);
    
    if (pController)
      pController->UpdateParams(pPlug, savedBypass);
    
    pPlug->OnRestoreState();
    
    return true;
  }
};

// Host
static void IPlugVST3GetHost(IPlugAPIBase* pPlug, Steinberg::FUnknown* context)
{
  Steinberg::Vst::String128 tmpStringBuf;
  char hostNameCString[128];
  Steinberg::FUnknownPtr<Steinberg::Vst::IHostApplication>pApp(context);
  
  if ((pPlug->GetHost() == kHostUninit) && pApp)
  {
    pApp->getName(tmpStringBuf);
    Steinberg::UString(tmpStringBuf, 128).toAscii(hostNameCString, 128);
    pPlug->SetHost(hostNameCString, 0); // Can't get version in VST3
  }
}

END_IPLUG_NAMESPACE
