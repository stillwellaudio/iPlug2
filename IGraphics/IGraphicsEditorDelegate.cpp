/*
 ==============================================================================

 This file is part of the iPlug 2 library. Copyright (C) the iPlug 2 developers.

 See LICENSE.txt for  more info.

 ==============================================================================
*/

#include "IGraphicsEditorDelegate.h"
#include "IGraphics.h"
#include "IControl.h"
#include <algorithm>
#include <cmath>
#include <climits>

#ifdef OS_LINUX
#include "IGraphicsLinux.h"
#endif

using namespace iplug;
using namespace igraphics;

IGEditorDelegate::IGEditorDelegate(int nParams)
: IEditorDelegate(nParams)
{  
}

IGEditorDelegate::~IGEditorDelegate()
{
}

void* IGEditorDelegate::OpenWindow(void* pParent)
{
#ifdef OS_LINUX
  if (mGraphics && static_cast<IGraphicsLinux*>(mGraphics.get())->IsInPlatformCallback())
  {
    fprintf(stderr, "Cannot reopen the Linux editor during graphics dispatch\n");
    return nullptr;
  }
  if (!PrepareGraphics())
    return nullptr;
#else
  IGEditorDelegate::CloseWindow();
  if(!mGraphics)
  {
    mGraphics = std::unique_ptr<IGraphics>(CreateGraphics());
    if (mLastWidth && mLastHeight && mLastScale)
      GetUI()->Resize(mLastWidth, mLastHeight, mLastScale);
  }
#endif
  
  if(mGraphics)
  {
    void* window = mGraphics->OpenWindow(pParent);
#ifdef OS_LINUX
    if (!window)
      CloseWindow();
#endif
    return window;
  }
  else
    return nullptr;
}

void IGEditorDelegate::CloseWindow()
{
#ifdef OS_LINUX
  if (!mGraphics)
    return;
  auto* graphics = static_cast<IGraphicsLinux*>(mGraphics.get());
  if (graphics->IsInPlatformCallback())
  {
    graphics->RequestWindowClose();
    return;
  }
#endif
  if (!mClosing)
  {
    mClosing = true;
#ifdef OS_LINUX
    if (mGraphics->WindowIsOpen())
      IEditorDelegate::CloseWindow();
#else
    if (mGraphics)
      IEditorDelegate::CloseWindow();
#endif
  
    if (mGraphics)
    {
      mLastWidth = mGraphics->Width();
      mLastHeight = mGraphics->Height();
      mLastScale = mGraphics->GetDrawScale();
      mGraphics->CloseWindow();
      mGraphics = nullptr;
    }
    
    mClosing = false;
  }
}

#ifdef OS_LINUX
bool IGEditorDelegate::PrepareGraphics()
{
  if (!mGraphics)
  {
    mGraphics.reset(CreateGraphics());
    if (!mGraphics)
      return false;
    if (mLastWidth && mLastHeight && mLastScale)
      mGraphics->Resize(mLastWidth, mLastHeight, mLastScale);
    if (mHostScreenScale > 0.f)
      mGraphics->SetScreenScale(mHostScreenScale);
    SetEditorSize(mGraphics->WindowWidth() * mGraphics->GetScreenScale(),
                  mGraphics->WindowHeight() * mGraphics->GetScreenScale());
  }
  return true;
}

bool IGEditorDelegate::SetHostScreenScale(float scale)
{
  if (!std::isfinite(scale) || scale <= 0.f || !PrepareGraphics())
    return false;
  const double width = mGraphics->WindowWidth() * static_cast<double>(scale);
  const double height = mGraphics->WindowHeight() * static_cast<double>(scale);
  if (width < 1. || height < 1. || width >= INT_MAX || height >= INT_MAX)
    return false;
  mHostScreenScale = scale;
  static_cast<IGraphicsLinux*>(mGraphics.get())->SetScreenScaleFromHost(scale);
  return true;
}

bool IGEditorDelegate::CloseWindowIfRequested()
{
  if (mGraphics && !static_cast<IGraphicsLinux*>(mGraphics.get())->IsInPlatformCallback() &&
      static_cast<IGraphicsLinux*>(mGraphics.get())->WindowCloseRequested())
  {
    CloseWindow();
    return true;
  }
  return false;
}
#endif

void IGEditorDelegate::OnParentWindowResize(int width, int height)
{
  if (auto* pGraphics = GetUI()) 
  {
    if (width <= 0 || height <= 0)
      return;
#ifdef OS_LINUX
    static_cast<IGraphicsLinux*>(pGraphics)->ResizeFromHost(width, height);
#else
    const auto platformScale = pGraphics->GetPlatformWindowScale();
    const int windowWidth = static_cast<int>(width / platformScale);
    const int windowHeight = static_cast<int>(height / platformScale);

    // Layout-only editors retain the default Scale enum, but an explicitly
    // attached Scale resizer can legitimately request layout callbacks too.
    if (pGraphics->GetResizerMode() == EUIResizerMode::Scale
        && (pGraphics->HasCornerResizer() || !pGraphics->GetLayoutOnResize()))
    {
      // Host callbacks can acknowledge earlier UI requests after the next
      // drag/snap request. Preserve the logical canvas instead of resetting
      // its draw scale and turning that acknowledgment into a layout resize.
      const int logicalWidth = pGraphics->Width();
      const int logicalHeight = pGraphics->Height();
      // Platform dimensions truncate a second time at fractional display DPI.
      // Check the neighboring integer too: division can round just above
      // an integer that already produces the requested platform dimension.
      const auto innerDimension = [&](int dimension) {
        int inner = static_cast<int>(std::ceil(dimension / platformScale));
        if (static_cast<int>((inner - 1) * platformScale) == dimension)
          --inner;
        else if (static_cast<int>(inner * platformScale) < dimension)
          ++inner;
        return inner;
      };
      const int scaledWidth = innerDimension(width);
      const int scaledHeight = innerDimension(height);
      const float scaleX = static_cast<float>(scaledWidth) / logicalWidth;
      const float scaleY = static_cast<float>(scaledHeight) / logicalHeight;
      const auto matches = [&](float scale) {
        return scale == pGraphics->ConstrainDrawScale(scale)
            && static_cast<int>(static_cast<int>(logicalWidth * scale) * platformScale) == width
            && static_cast<int>(static_cast<int>(logicalHeight * scale) * platformScale) == height;
      };
      float drawScale = pGraphics->GetDrawScale();
      if (!matches(drawScale))
      {
        // Division and the two truncated products can round in opposite
        // directions. Check the boundary and adjacent representable scales.
        const float boundary = pGraphics->ConstrainDrawScale(std::max(scaleX, scaleY));
        drawScale = boundary;
        if (!matches(drawScale))
          drawScale = std::nextafter(boundary, 0.f);
        if (!matches(drawScale))
          drawScale = std::nextafter(boundary, boundary + 1.f);
      }
      if (matches(drawScale))
      {
        pGraphics->Resize(logicalWidth, logicalHeight, drawScale, false);
        return;
      }
      // Fixed-canvas scaling editors cannot reflow into an arbitrary or
      // out-of-range host rectangle; ignore it rather than mutating the
      // logical canvas and poisoning CloseWindow()/OpenWindow().
      if (!pGraphics->GetLayoutOnResize())
        return;
    }
    // Responsive layouts and host sizes that cannot be represented by a
    // permitted uniform scale keep the existing logical-canvas resize path.
    pGraphics->Resize(windowWidth, windowHeight, 1.0f, false);
#endif
  }
}

void IGEditorDelegate::SetScreenScale(float scale)
{
#ifdef OS_LINUX
  SetHostScreenScale(scale);
#else
  if (GetUI())
    mGraphics->SetScreenScale(scale);
#endif
}

bool IGEditorDelegate::ConstrainHostEditorResize(int& w, int& h) const
{
  if (const auto* pGraphics = GetUI())
  {
    if (pGraphics->GetResizerMode() == EUIResizerMode::Scale && !pGraphics->GetLayoutOnResize())
    {
      const int logicalWidth = pGraphics->Width();
      const int logicalHeight = pGraphics->Height();
      const float platformScale = pGraphics->GetPlatformWindowScale();
      if (logicalWidth > 0 && logicalHeight > 0 && platformScale > 0.f)
      {
        const float currentScale = pGraphics->GetDrawScale();
        const float scaleX = (static_cast<float>(w) / platformScale) / static_cast<float>(logicalWidth);
        const float scaleY = (static_cast<float>(h) / platformScale) / static_cast<float>(logicalHeight);
        const float chosenScale = (std::fabs(scaleX - currentScale) >= std::fabs(scaleY - currentScale)) ? scaleX : scaleY;
        const float clampedScale = pGraphics->ConstrainDrawScale(chosenScale);
        const int targetW = static_cast<int>(static_cast<int>(logicalWidth * clampedScale) * platformScale);
        const int targetH = static_cast<int>(static_cast<int>(logicalHeight * clampedScale) * platformScale);
        if (w == targetW && h == targetH)
          return true;
        w = targetW;
        h = targetH;
        return false;
      }
    }
  }
  return IEditorDelegate::ConstrainEditorResize(w, h);
}

void IGEditorDelegate::SendControlValueFromDelegate(int ctrlTag, double normalizedValue)
{
  if(!mGraphics)
    return;

  IControl* pControl = mGraphics->GetControlWithTag(ctrlTag);
  
  assert(pControl);
  
  if(pControl)
  {
    pControl->SetValueFromDelegate(normalizedValue);
  }
}

void IGEditorDelegate::SendControlMsgFromDelegate(int ctrlTag, int msgTag, int dataSize, const void* pData)
{
  if(!mGraphics)
    return;
  
  IControl* pControl = mGraphics->GetControlWithTag(ctrlTag);
  
  assert(pControl);
  
  if(pControl)
  {
    pControl->OnMsgFromDelegate(msgTag, dataSize, pData);
  }
}

void IGEditorDelegate::SendParameterValueFromDelegate(int paramIdx, double value, bool normalized)
{
  if(mGraphics)
  {
    if (!normalized)
      value = GetParam(paramIdx)->ToNormalized(value);

    for (int c = 0; c < mGraphics->NControls(); c++)
    {
      IControl* pControl = mGraphics->GetControl(c);
      
      int nVals = pControl->NVals();
      
      for(int v = 0; v < nVals; v++)
      {
        if (pControl->GetParamIdx(v) == paramIdx)
        {
          pControl->SetValueFromDelegate(value, v);
          // Could be more than one, don't break until we check them all.
        }
      }

    }
  }
  
  IEditorDelegate::SendParameterValueFromDelegate(paramIdx, value, normalized);
}

void IGEditorDelegate::SendMidiMsgFromDelegate(const IMidiMsg& msg)
{
  if(mGraphics)
  {
    for (auto c = 0; c < mGraphics->NControls(); c++) // TODO: could keep a map
    {
      IControl* pControl = mGraphics->GetControl(c);
      
      if (pControl->GetWantsMidi())
      {
        pControl->OnMidi(msg);
      }
    }
  }
  
  IEditorDelegate::SendMidiMsgFromDelegate(msg);
}

bool IGEditorDelegate::SerializeEditorSize(IByteChunk& data) const
{
  bool savedOK = true;
    
  int width = mGraphics ? mGraphics->Width() : mLastWidth;
  int height = mGraphics ? mGraphics->Height() : mLastHeight;
  float scale = mGraphics ? mGraphics->GetDrawScale() : mLastScale;
    
  savedOK &= (data.Put(&width) > 0);
  savedOK &= (data.Put(&height) > 0);
  savedOK &= (data.Put(&scale) > 0);

  return savedOK;
}

int IGEditorDelegate::UnserializeEditorSize(const IByteChunk& data, int startPos)
{
  int width = 0;
  int height = 0;
  float scale = 0.f;
    
  startPos = data.Get(&width, startPos);
  startPos = data.Get(&height, startPos);
  startPos = data.Get(&scale, startPos);
  if (startPos < 0)
    return startPos;

  constexpr int kMaxDeserializedEditorDim = 16384;
  const bool valid = width > 0 && height > 0 &&
                     width <= kMaxDeserializedEditorDim && height <= kMaxDeserializedEditorDim &&
                     std::isfinite(scale) && scale > 0.f && scale <= 16.f;
  if (!valid)
    return startPos;
    
  if (GetUI())
  {
    GetUI()->Resize(width, height, scale);
  }
  else
  {
    mLastWidth = width;
    mLastHeight = height;
    mLastScale = scale;
  }
    
  return startPos;
}

bool IGEditorDelegate::SerializeEditorState(IByteChunk& chunk) const
{
  return SerializeEditorSize(chunk);
}

int IGEditorDelegate::UnserializeEditorState(const IByteChunk& chunk, int startPos)
{
  return UnserializeEditorSize(chunk, startPos);
}

bool IGEditorDelegate::OnKeyDown(const IKeyPress& key)
{
  IGraphics* pGraphics = GetUI();
  
  if (pGraphics)
  {
    float x, y;
    pGraphics->GetMouseLocation(x, y);
    return pGraphics->OnKeyDown(x, y, key);
  }
  else
    return false;
}

bool IGEditorDelegate::OnKeyUp(const IKeyPress& key)
{
  IGraphics* pGraphics = GetUI();

  if (pGraphics)
  {
    float x, y;
    pGraphics->GetMouseLocation(x, y);
    return pGraphics->OnKeyUp(x, y, key);
  }
  else
    return false;
}
