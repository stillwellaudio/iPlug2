/*
 ==============================================================================

 This file is part of the iPlug 2 library. Copyright (C) the iPlug 2 developers.

 See LICENSE.txt for  more info.

 ==============================================================================
*/

#pragma once

#include "IPlugLogger.h"

BEGIN_IPLUG_NAMESPACE
BEGIN_IGRAPHICS_NAMESPACE

namespace DragAndDropHelpers 
{ 
class DropSource : public IDropSource 
{
public:
  DropSource() {}
  ~DropSource() 
  {
    assert(mRefCount == 0);
  }

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID refiid, void** resultHandle) override 
  {
    if (!resultHandle)
      return E_POINTER;

    if (refiid == IID_IDropSource || refiid == IID_IUnknown)
    {
      *resultHandle = this;
      AddRef();
      return S_OK;
    }
    *resultHandle = nullptr;
    return E_NOINTERFACE;
  }

  ULONG STDMETHODCALLTYPE AddRef () override { return static_cast<ULONG>(InterlockedIncrement(&mRefCount)); }
  ULONG STDMETHODCALLTYPE Release() override 
  {
    LONG refCount = InterlockedDecrement(&mRefCount);
    assert(refCount >= 0);
    if (refCount <= 0)
    {
      delete this;
    }
    return static_cast<ULONG>(refCount > 0 ? refCount : 0);
  }

  // IDropSource methods
  HRESULT STDMETHODCALLTYPE QueryContinueDrag(BOOL escapeKeyPressed, DWORD grfKeyState) override 
  {
    if (escapeKeyPressed == TRUE) 
    {
      DBGMSG("DropSource: escapeKeyPressed, abort dnd\n");
      return DRAGDROP_S_CANCEL;
    }

    if ((grfKeyState & MK_LBUTTON) == 0) 
    {
      return DRAGDROP_S_DROP;
    }
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE GiveFeedback(DWORD /*dwEffect*/) override 
  {
    return DRAGDROP_S_USEDEFAULTCURSORS;
  }
private:
  LONG mRefCount = 1;
};

static void deepFormatCopy(FORMATETC& dest, const FORMATETC& source) 
{
  dest = source;
  dest.ptd = nullptr;
  if (source.ptd != nullptr && source.ptd->tdSize >= sizeof(DVTARGETDEVICE))
  {
    dest.ptd = (DVTARGETDEVICE*) CoTaskMemAlloc(source.ptd->tdSize);
    if (dest.ptd != nullptr) 
    {
      memcpy(dest.ptd, source.ptd, source.ptd->tdSize);
    }
  }
}

// Enum class, seems necessary for some reason
struct EnumFORMATETC final : public IEnumFORMATETC
{
  EnumFORMATETC(const FORMATETC* f)
  {
    memset(&mFormat, 0, sizeof(mFormat));
    if (f)
      deepFormatCopy(mFormat, *f);
  }

  ~EnumFORMATETC()
  {
    if (mFormat.ptd)
      CoTaskMemFree(mFormat.ptd);
  }

  ULONG STDMETHODCALLTYPE AddRef(void) override { return static_cast<ULONG>(InterlockedIncrement(&mRefCount)); }
  ULONG STDMETHODCALLTYPE Release(void) override
  {
    LONG refCount = InterlockedDecrement(&mRefCount);
    assert(refCount >= 0);
    if (refCount <= 0)
    {
      delete this;
    }
    return static_cast<ULONG>(refCount > 0 ? refCount : 0);
  }

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID refiid, void **resultHandle) override
  {
    if (!resultHandle)
      return E_POINTER;

    if (refiid == IID_IEnumFORMATETC || refiid == IID_IUnknown)
    {
      AddRef();
      *resultHandle = this;
      return S_OK;
    }
    *resultHandle = nullptr;
    return E_NOINTERFACE;
  }

  HRESULT STDMETHODCALLTYPE Clone (IEnumFORMATETC** resultHandle) override
  {
    if (resultHandle == nullptr) 
    {
      return E_POINTER;
    }
    EnumFORMATETC* copyObj = new EnumFORMATETC(&mFormat);
    copyObj->mCounter = mCounter;
    *resultHandle = copyObj;
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE Next (ULONG celt, FORMATETC *pFormat, ULONG* pceltFetched) override
  {
    if (pceltFetched != nullptr) 
    {
      *pceltFetched = 0;
    } 
    else if (celt != 1)
    {
      return S_FALSE;
    }

    if (mCounter == 0 && celt > 0 && pFormat != nullptr) 
    {
      deepFormatCopy(pFormat[0], mFormat);
      mCounter++;
      if (pceltFetched != nullptr) 
      {
        *pceltFetched = 1;
      }
      return S_OK;
    }
    return S_FALSE;
  }

  HRESULT STDMETHODCALLTYPE Skip (ULONG celt) override
  {
    if (celt == 0)
      return S_OK;

    if (mCounter >= 1 || celt > static_cast<ULONG>(1 - mCounter))
    {
      mCounter = 1;
      return S_FALSE;
    }
    mCounter += static_cast<int>(celt);
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE Reset() override
  {
    mCounter = 0;
    return S_OK;
  }

private:
  LONG mRefCount = 1;
  FORMATETC mFormat;
  int mCounter = 0;
};

// Object that carries the DnD payload. TODO: also support text/string?
class DataObject : public IDataObject 
{
public:
  DataObject(const FORMATETC* f, const char *filePath)
  {
    memset(&mFormat, 0, sizeof(mFormat));
    if (f)
      deepFormatCopy(mFormat, *f);
    mFilePath = filePath ? filePath : "";
  }
  
  virtual ~DataObject() 
  {
    assert(mRefCount == 0);
    if (mFormat.ptd)
      CoTaskMemFree(mFormat.ptd);
  }
  
  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID refiid, void **resultHandle) override
  {
    if (!resultHandle)
      return E_POINTER;

    if (refiid == IID_IDataObject || refiid == IID_IUnknown) 
    { // note: it seems that IUnknown must be supported here, don't know why
      AddRef();
      *resultHandle=this;
      return S_OK;
    }
    *resultHandle = NULL;
    return E_NOINTERFACE;
  }

  ULONG STDMETHODCALLTYPE AddRef() override { return static_cast<ULONG>(InterlockedIncrement(&mRefCount)); }
  ULONG STDMETHODCALLTYPE Release() override
  {
    LONG refCount = InterlockedDecrement(&mRefCount);
    assert(refCount >= 0);
    if (refCount <= 0)
    {
      delete this;
    }
    return static_cast<ULONG>(refCount > 0 ? refCount : 0);
  }

  bool acceptFormat(FORMATETC *f) 
  {
    return (f->dwAspect & DVASPECT_CONTENT) && (f->tymed & TYMED_HGLOBAL) && (f->cfFormat == CF_HDROP);
  }
  
  HRESULT STDMETHODCALLTYPE GetData(FORMATETC *pFormat, STGMEDIUM *pMedium) override
  {
    if (pFormat == nullptr || pMedium == nullptr)
    {
      return E_INVALIDARG;
    }

    if (acceptFormat(pFormat) == false) 
    {
      return DV_E_FORMATETC;
    }

    UTF8AsUTF16 pathWide(mFilePath.c_str());
    // GHND ensures that the memory is zeroed
    HDROP hGlobal = (HDROP)GlobalAlloc(GHND, sizeof(DROPFILES) + (sizeof(wchar_t) * (pathWide.GetLength() + 2)));

    if (!hGlobal) 
    {
      DBGMSG("DataObject::GetData ERROR: GlobalAlloc returned null, aborting.\n");
      return E_OUTOFMEMORY;
    }

    DROPFILES* pDropFiles = (DROPFILES*) GlobalLock(hGlobal);
    if (!pDropFiles) 
    {
      DBGMSG("DataObject::GetData ERROR: GlobalLock returned null, aborting.\n");
      GlobalFree(hGlobal);
      return E_OUTOFMEMORY;
    }
    // Populate the dropfile structure and copy the file path
    pDropFiles->pFiles = sizeof(DROPFILES);
    pDropFiles->fWide = true;
    std::copy_n(pathWide.Get(), pathWide.GetLength(), reinterpret_cast<wchar_t*>(&pDropFiles[1]));

    // not sure if this is necessary to set the medium but why not
    pMedium->tymed = TYMED_HGLOBAL;
    pMedium->hGlobal = hGlobal;
    pMedium->pUnkForRelease = nullptr;

    GlobalUnlock(hGlobal);

    return S_OK;
  }
  
  HRESULT STDMETHODCALLTYPE QueryGetData( FORMATETC *pFormat ) override
  {
    if (pFormat == nullptr) 
    {
      return E_INVALIDARG;
    }

    if (acceptFormat(pFormat) == false) 
    {
      return DV_E_FORMATETC;
    }
  
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE GetCanonicalFormatEtc(FORMATETC*, FORMATETC* pFormatOut) override
  {
    if (!pFormatOut)
      return E_POINTER;

    pFormatOut->ptd = nullptr;
    return E_NOTIMPL;
  }

  HRESULT STDMETHODCALLTYPE EnumFormatEtc(DWORD direction, IEnumFORMATETC** resultHandle) override 
  {
    if (!resultHandle) 
    {
      return E_POINTER;
    }
    if (direction == DATADIR_GET) 
    {
      *resultHandle = new EnumFORMATETC(&mFormat);
      return S_OK;
    }
    *resultHandle = nullptr;
    return E_NOTIMPL;
  }

  // unimplemented (unnecessary?) functions
  HRESULT STDMETHODCALLTYPE GetDataHere(FORMATETC*, STGMEDIUM*) override { return E_NOTIMPL; }
  HRESULT STDMETHODCALLTYPE SetData(FORMATETC*, STGMEDIUM*, BOOL) override { return E_NOTIMPL; }
  HRESULT STDMETHODCALLTYPE DAdvise(FORMATETC*, DWORD, IAdviseSink*, DWORD*) override { return E_NOTIMPL; }
  HRESULT STDMETHODCALLTYPE DUnadvise(DWORD) override { return E_NOTIMPL; }
  HRESULT STDMETHODCALLTYPE EnumDAdvise(IEnumSTATDATA**) override { return E_NOTIMPL; }
private:
  LONG mRefCount = 1;
  std::string mFilePath;
  FORMATETC mFormat;
};
} // end of DragAndDropHelpers namespace

END_IGRAPHICS_NAMESPACE
END_IPLUG_NAMESPACE