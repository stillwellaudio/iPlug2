 /*
 ==============================================================================
 
  MIT License

  iPlug2 WebView Library
  Copyright (c) 2024 Oliver Larkin

  Permission is hereby granted, free of charge, to any person obtaining a copy
  of this software and associated documentation files (the "Software"), to deal
  in the Software without restriction, including without limitation the rights
  to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
  copies of the Software, and to permit persons to whom the Software is
  furnished to do so, subject to the following conditions:

  The above copyright notice and this permission notice shall be included in all
  copies or substantial portions of the Software.

  THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
  IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
  FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
  AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
  LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
  OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
  SOFTWARE.
 
 ==============================================================================
*/

#pragma once

#include <limits>
#include <string>
#include "IPlugEditorDelegate.h"
#include "IPlugWebView.h"
#include "wdl_base64.h"
#include "json.hpp"
#include <functional>
#include <filesystem>

/**
 * @file
 * @copydoc WebViewEditorDelegate
 */

BEGIN_IPLUG_NAMESPACE

/** An editor delegate base class that uses a platform native webview for the UI
* @ingroup EditorDelegates */
class WebViewEditorDelegate : public IEditorDelegate
                            , public IWebView
{
  static constexpr int kDefaultMaxJSStringLength = 8192;
  
public:
  WebViewEditorDelegate(int nParams);
  virtual ~WebViewEditorDelegate();
  
  //IEditorDelegate
  void* OpenWindow(void* pParent) override;
  
  void CloseWindow() override
  {
    CloseWebView();
  }

  void SendControlValueFromDelegate(int ctrlTag, double normalizedValue) override
  {
    WDL_String str;
    str.SetFormatted(mMaxJSStringLength, "SCVFD(%i, %f)", ctrlTag, normalizedValue);
    EvaluateJavaScript(str.Get());
  }

  void SendControlMsgFromDelegate(int ctrlTag, int msgTag, int dataSize, const void* pData) override
  {
    WDL_String str;
    std::vector<char> base64;
    base64.resize(GetBase64Length(dataSize) + 1);
    wdl_base64encode(reinterpret_cast<const unsigned char*>(pData), base64.data(), dataSize);
    str.SetFormatted(mMaxJSStringLength, "SCMFD(%i, %i, %i, '%s')", ctrlTag, msgTag, dataSize, base64.data());
    EvaluateJavaScript(str.Get());
  }

  void SendParameterValueFromDelegate(int paramIdx, double value, bool normalized) override
  {
    WDL_String str;
    
    if (!normalized)
    {
      value = GetParam(paramIdx)->ToNormalized(value);
    }
    
    str.SetFormatted(mMaxJSStringLength, "SPVFD(%i, %f)", paramIdx, value);
    EvaluateJavaScript(str.Get());
  }

  void SendArbitraryMsgFromDelegate(int msgTag, int dataSize, const void* pData) override
  {
    WDL_String str;
    std::vector<char> base64;
    if (dataSize)
    {
      base64.resize(GetBase64Length(dataSize) + 1);
      wdl_base64encode(reinterpret_cast<const unsigned char*>(pData), base64.data(), dataSize);
    }
    str.SetFormatted(mMaxJSStringLength, "SAMFD(%i, %i, '%s')", msgTag, static_cast<int>(base64.size()), base64.empty() ? "" : base64.data());
    EvaluateJavaScript(str.Get());
  }
  
  void SendMidiMsgFromDelegate(const IMidiMsg& msg) override
  {
    WDL_String str;
    str.SetFormatted(mMaxJSStringLength, "SMMFD(%i, %i, %i)", msg.mStatus, msg.mData1, msg.mData2);
    EvaluateJavaScript(str.Get());
  }
  
  bool OnKeyDown(const IKeyPress& key) override;
  bool OnKeyUp(const IKeyPress& key) override;

  // IWebView

  void SendJSONFromDelegate(const nlohmann::json& jsonMessage)
  {
    SendArbitraryMsgFromDelegate(-1, static_cast<int>(jsonMessage.dump().size()), jsonMessage.dump().c_str());
  }

  void OnMessageFromWebView(const char* jsonStr) override
  {
    if (!jsonStr)
      return;

    auto json = nlohmann::json::parse(jsonStr, nullptr, false);
    if (!json.is_object() || !json.contains("msg") || !json["msg"].is_string())
      return;

    const auto& msg = json["msg"].get_ref<const std::string&>();

    if (msg == "SPVFUI")
    {
      if (!json.contains("paramIdx") || !json["paramIdx"].is_number_integer() ||
          !json.contains("value") || !json["value"].is_number())
        return;
      const int paramIdx = json["paramIdx"].get<int>();
      if (paramIdx < 0 || paramIdx >= NParams())
        return;
      SendParameterValueFromUI(paramIdx, json["value"].get<double>());
    }
    else if (msg == "BPCFUI")
    {
      if (!json.contains("paramIdx") || !json["paramIdx"].is_number_integer())
        return;
      const int paramIdx = json["paramIdx"].get<int>();
      if (paramIdx < 0 || paramIdx >= NParams())
        return;
      BeginInformHostOfParamChangeFromUI(paramIdx);
    }
    else if (msg == "EPCFUI")
    {
      if (!json.contains("paramIdx") || !json["paramIdx"].is_number_integer())
        return;
      const int paramIdx = json["paramIdx"].get<int>();
      if (paramIdx < 0 || paramIdx >= NParams())
        return;
      EndInformHostOfParamChangeFromUI(paramIdx);
    }
    else if (msg == "SAMFUI")
    {
      if (!json.contains("msgTag") || !json["msgTag"].is_number_integer() ||
          !json.contains("ctrlTag") || !json["ctrlTag"].is_number_integer())
        return;

      std::vector<unsigned char> base64;

      if (json.contains("data") && json["data"].is_string())
      {
        const auto& dStr = json["data"].get_ref<const std::string&>();
        const size_t dSize = dStr.size();
        if (dSize > 0 && dSize <= static_cast<size_t>(std::numeric_limits<int>::max()) / 3)
        {
          size_t numPaddingBytes = 0;
          if (dSize >= 2 && dStr[dSize - 2] == '=')
            numPaddingBytes = 2;
          else if (dSize >= 1 && dStr[dSize - 1] == '=')
            numPaddingBytes = 1;

          const size_t rawDecoded = (dSize / 4) * 3 + ((dSize % 4) * 3) / 4;
          if (rawDecoded > numPaddingBytes)
          {
            const size_t decodedSize = rawDecoded - numPaddingBytes;
            base64.resize(decodedSize);
            wdl_base64decode(dStr.c_str(), base64.data(), static_cast<int>(base64.size()));
          }
        }
      }

      SendArbitraryMsgFromUI(json["msgTag"].get<int>(), json["ctrlTag"].get<int>(), static_cast<int>(base64.size()), base64.data());
    }
    else if (msg == "SMMFUI")
    {
      if (!json.contains("statusByte") || !json["statusByte"].is_number_integer() ||
          !json.contains("dataByte1") || !json["dataByte1"].is_number_integer() ||
          !json.contains("dataByte2") || !json["dataByte2"].is_number_integer())
        return;
      IMidiMsg midiMsg {0, json["statusByte"].get<uint8_t>(),
                           json["dataByte1"].get<uint8_t>(),
                           json["dataByte2"].get<uint8_t>()};
      SendMidiMsgFromUI(midiMsg);
    }
    else if (msg == "SKPFUI")
    {
      if (!json.contains("keyCode") || !json["keyCode"].is_number_integer() ||
          !json.contains("utf8") || !json["utf8"].is_string() ||
          !json.contains("S") || !json["S"].is_boolean() ||
          !json.contains("C") || !json["C"].is_boolean() ||
          !json.contains("A") || !json["A"].is_boolean() ||
          !json.contains("isUp") || !json["isUp"].is_boolean())
        return;
      IKeyPress keyPress = ConvertToIKeyPress(json["keyCode"].get<uint32_t>(), json["utf8"].get_ref<const std::string&>().c_str(), json["S"].get<bool>(), json["C"].get<bool>(), json["A"].get<bool>());
      json["isUp"].get<bool>() ? OnKeyUp(keyPress) : OnKeyDown(keyPress); // return value not used
    }
  }

  void Resize(int width, int height);
  
  void OnParentWindowResize(int width, int height) override;

  void OnWebViewReady() override
  {
    if (mEditorInitFunc)
    {
      mEditorInitFunc();
    }
  }
  
  void OnWebContentLoaded() override
  {
    nlohmann::json msg;
    
    msg["id"] = "params";
    std::vector<nlohmann::json> params;
    for (int idx = 0; idx < NParams(); idx++)
    {
      WDL_String jsonStr;
      IParam* pParam = GetParam(idx);
      pParam->GetJSON(jsonStr, idx);
      nlohmann::json paramMsg = nlohmann::json::parse(jsonStr.Get(), nullptr, true);
      params.push_back(paramMsg);
    }
    msg["params"] = params;

    SendJSONFromDelegate(msg);
    
    OnUIOpen();
  }
  
  void SetMaxJSStringLength(int length)
  {
    mMaxJSStringLength = length;
  }

  /** Load index.html (from plugin src dir in debug builds, and from bundle in release builds) on desktop
   * Note: if your debug build is code-signed with the hardened runtime It won't be able to load the file outside it's sandbox, and this
   * will fail.
   * On iOS, this will load index.html from the bundle
   * @param pathOfPluginSrc - path to the plugin src directory
   * @param bundleid - the bundle id, used to load the correct index.html from the bundle
   */
  void LoadIndexHtml(const char* pathOfPluginSrc, const char* bundleid)
  {
#if !defined OS_IOS && defined _DEBUG && !defined OS_LINUX
    namespace fs = std::filesystem;
    
    fs::path mainPath(pathOfPluginSrc);
    fs::path indexRelativePath = mainPath.parent_path() / "Resources" / "web" / "index.html";

    LoadFile(indexRelativePath.string().c_str(), nullptr);
#else
    LoadFile("index.html", bundleid); // TODO: make this work for windows
#endif
  }

protected:
  int mMaxJSStringLength = kDefaultMaxJSStringLength;
  std::function<void()> mEditorInitFunc = nullptr;
  void* mView = nullptr;
  
private:
  IKeyPress ConvertToIKeyPress(uint32_t keyCode, const char* utf8, bool shift, bool ctrl, bool alt)
  {
    return IKeyPress(utf8, DOMKeyToVirtualKey(keyCode), shift,ctrl, alt);
  }

  static int GetBase64Length(int dataSize)
  {
    return static_cast<int>(4. * std::ceil((static_cast<double>(dataSize) / 3.)));
  }

#if defined OS_MAC || defined OS_IOS
  void ResizeWebViewAndHelper(float width, float height);
#endif
};

END_IPLUG_NAMESPACE
