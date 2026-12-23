// SPDX-License-Identifier: MIT
#include "wos_translator.h"

#include <windows.h>
#include <unknwn.h>
#include <dxcapi.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

#include "wos_common_text.h"  // kCommonText: wos_xenos_common.hlsli

std::string translate_ucode(bool pixel, const std::vector<uint8_t>& ucode, uint32_t interp, uint32_t pos,
                            std::string_view include);

extern "C" void* wos_translate_shader(void* create, int pixel, const uint8_t* code, size_t code_size,
                                      uint32_t interp, size_t* size, char* error, size_t error_size) {
  *size = 0;
  auto say = [&](const char* what) { std::snprintf(error, error_size, "%s", what); };
  const bool solid = (interp >> 30) & 1u;
  const uint32_t trim = interp & (1u << 29), pos = (interp >> 8) & 0xFFFFu;
  std::string hlsl = translate_ucode(pixel != 0, std::vector<uint8_t>(code, code + code_size), (interp & 0xFFu) | trim,
                                     pos ? pos - 1 : 0xFFu, kCommonText);
  if (solid) hlsl.insert(0, "#define WOS_SOLID 1\n");
  IDxcCompiler3* dxc = nullptr;
  if (FAILED(reinterpret_cast<DxcCreateInstanceProc>(create)(CLSID_DxcCompiler, __uuidof(IDxcCompiler3),
                                                             reinterpret_cast<void**>(&dxc)))) {
    say("no IDxcCompiler3");
    return nullptr;
  }
  const DxcBuffer source{hlsl.data(), hlsl.size(), DXC_CP_UTF8};
  LPCWSTR args[] = {L"-T", pixel ? L"ps_6_0" : L"vs_6_0", L"-E", L"main", L"-HV", L"2021"};
  IDxcResult* result = nullptr;
  HRESULT hr = dxc->Compile(&source, args, 6, nullptr, __uuidof(IDxcResult), reinterpret_cast<void**>(&result));
  void* out = nullptr;
  if (SUCCEEDED(hr) && result) {
    HRESULT status = E_FAIL;
    result->GetStatus(&status);
    IDxcBlob* blob = nullptr;
    if (SUCCEEDED(status)) result->GetOutput(DXC_OUT_OBJECT, __uuidof(IDxcBlob), reinterpret_cast<void**>(&blob), nullptr);
    if (blob && blob->GetBufferSize()) {
      *size = blob->GetBufferSize();
      out = std::malloc(*size);
      std::memcpy(out, blob->GetBufferPointer(), *size);
    } else {
      IDxcBlobUtf8* text = nullptr;
      result->GetOutput(DXC_OUT_ERRORS, __uuidof(IDxcBlobUtf8), reinterpret_cast<void**>(&text), nullptr);
      say(text && text->GetStringLength() ? text->GetStringPointer() : "compilation failed");
      if (text) text->Release();
    }
    if (blob) blob->Release();
  } else {
    say("Compile failed");
  }
  if (result) result->Release();
  dxc->Release();
  return out;
}

extern "C" void wos_translator_free(void* dxil) { std::free(dxil); }
