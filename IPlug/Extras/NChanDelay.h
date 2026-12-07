/*
 ==============================================================================
 
 This file is part of the iPlug 2 library. Copyright (C) the iPlug 2 developers. 
 
 See LICENSE.txt for  more info.
 
 ==============================================================================
*/

#pragma once
#include <limits>
#include "IPlugPlatform.h"

BEGIN_IPLUG_NAMESPACE

// A static delayline used to delay bypassed signals to match mLatency in AAX/VST3/AU
template<typename T>
class NChanDelayLine
{
public:
  NChanDelayLine(int nInputChans = 2, int nOutputChans = 2)
  : mNInChans(nInputChans > 0 ? static_cast<uint32_t>(nInputChans) : 0u)
  , mNOutChans(nOutputChans > 0 ? static_cast<uint32_t>(nOutputChans) : 0u)
  {}

  void SetDelayTime(int delayTimeSamples)
  {
    if (delayTimeSamples <= 0 || mNInChans == 0)
    {
      mDTSamples = 0;
      mBuffer.Resize(0);
      mWriteAddress = 0;
      return;
    }

    const size_t maxSamples = static_cast<size_t>(std::numeric_limits<int>::max()) / (static_cast<size_t>(mNInChans) * sizeof(T));
    if (static_cast<size_t>(delayTimeSamples) > maxSamples)
    {
      mDTSamples = 0;
      mBuffer.Resize(0);
      mWriteAddress = 0;
      return;
    }

    const int totalSamples = static_cast<int>(static_cast<size_t>(mNInChans) * static_cast<size_t>(delayTimeSamples));
    if (!mBuffer.ResizeOK(totalSamples) || mBuffer.GetSize() != totalSamples)
    {
      mDTSamples = 0;
      mBuffer.Resize(0);
      mWriteAddress = 0;
      return;
    }

    mDTSamples = static_cast<uint32_t>(delayTimeSamples);
    mWriteAddress = 0;
    ClearBuffer();
  }

  void ClearBuffer()
  {
    if (mBuffer.GetSize() > 0 && mBuffer.Get())
      memset(mBuffer.Get(), 0, static_cast<size_t>(mBuffer.GetSize()) * sizeof(T));
  }

  int GetDelayTime() const { return static_cast<int>(mDTSamples); }

  void ProcessBlock(T** inputs, T** outputs, int nFrames)
  {
    if (nFrames <= 0 || !inputs || !outputs)
      return;

    if (mDTSamples == 0)
    {
      for (uint32_t c = 0; c < mNInChans && c < mNOutChans; c++)
      {
        for (int s = 0; s < nFrames; ++s)
          outputs[c][s] = inputs[c][s];
      }

      return;
    }

    T* buffer = mBuffer.Get();
    if (!buffer)
      return;

    for (int s = 0 ; s < nFrames; ++s)
    {
      for (uint32_t c = 0; c < mNInChans; c++)
      {
        if (c < mNOutChans)
        {
          T input = inputs[c][s];
          const size_t offset = static_cast<size_t>(c) * static_cast<size_t>(mDTSamples);
          outputs[c][s] = buffer[offset + mWriteAddress];
          buffer[offset + mWriteAddress] = input;
        }
      }

      mWriteAddress++;
      mWriteAddress %= mDTSamples;
    }
  }

private:
  WDL_TypedBuf<T> mBuffer;
  uint32_t mNInChans, mNOutChans;
  uint32_t mWriteAddress = 0;
  uint32_t mDTSamples = 0;
} WDL_FIXALIGN;

END_IPLUG_NAMESPACE
