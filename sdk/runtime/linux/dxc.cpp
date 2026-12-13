// local patch, Linux: HLSL to SPIR-V with DXC's libdxcompiler.so beside the executable. DXC's headers define the
// Windows types they need themselves, so nothing else of the runtime is included here.
#include <dlfcn.h>
#include <unistd.h>

#include <cstdint>
#include <cstring>
#include <iterator>
#include <string>
#include <vector>

#include <dxc/dxcapi.h>

namespace gpu {

namespace {

DxcCreateInstanceProc Dxc() {
    static DxcCreateInstanceProc create = [] {
        // beside the executable first, then wherever the system has one
        char exe[4096];
        ssize_t n = readlink("/proc/self/exe", exe, sizeof(exe) - 1);
        std::string dir(exe, n > 0 ? size_t(n) : 0);
        dir.erase(dir.find_last_of('/') == std::string::npos ? 0 : dir.find_last_of('/'));
        void* m = dlopen((dir + "/libdxcompiler.so").c_str(), RTLD_NOW | RTLD_LOCAL);
        if (!m) m = dlopen("libdxcompiler.so", RTLD_NOW | RTLD_LOCAL);
        return reinterpret_cast<DxcCreateInstanceProc>(m ? dlsym(m, "DxcCreateInstance") : nullptr);
    }();
    return create;
}

std::wstring Wide(const std::string& s) { return std::wstring(s.begin(), s.end()); }

}  // namespace

bool DxcSpirv(const std::string& src, const std::string& entry, const std::string& profile, uint32_t texture_binding,
              uint32_t sampler_binding, std::vector<uint8_t>& code, std::string& errors) {
    // a compiler is not to be shared between threads: one per build thread
    thread_local CComPtr<IDxcCompiler3> compiler;
    if (!compiler && (!Dxc() || FAILED(Dxc()(CLSID_DxcCompiler, IID_PPV_ARGS(&compiler))))) {
        errors = "libdxcompiler.so not found";
        return false;
    }
    std::wstring target = Wide(profile);
    std::wstring main = Wide(entry);
    std::wstring textures = std::to_wstring(texture_binding);
    std::wstring samplers = std::to_wstring(sampler_binding);
    // the same arguments as on Windows (gpu/spirv.cpp)
    const wchar_t* args[] = {L"-spirv", L"-T", target.c_str(), L"-E", main.c_str(), L"-HV", L"2018",
                             L"-fspv-target-env=vulkan1.1", L"-fspv-entrypoint-name=main", L"-fvk-use-dx-position-w",
                             L"-fvk-b-shift", L"0", L"0", L"-fvk-t-shift", textures.c_str(), L"0",
                             L"-fvk-s-shift", samplers.c_str(), L"0"};
    DxcBuffer buf{src.data(), src.size(), DXC_CP_UTF8};
    CComPtr<IDxcResult> result;
    HRESULT status = E_FAIL;
    HRESULT hr = compiler->Compile(&buf, args, uint32_t(std::size(args)), nullptr, IID_PPV_ARGS(&result));
    if (SUCCEEDED(hr) && result) result->GetStatus(&status);
    if (FAILED(status)) {
        CComPtr<IDxcBlobUtf8> err;
        if (result) result->GetOutput(DXC_OUT_ERRORS, IID_PPV_ARGS(&err), nullptr);
        errors = err && err->GetStringLength() ? err->GetStringPointer() : "no compiler output";
        return false;
    }
    CComPtr<IDxcBlob> spirv;
    result->GetOutput(DXC_OUT_OBJECT, IID_PPV_ARGS(&spirv), nullptr);
    if (!spirv) {
        errors = "no SPIR-V out";
        return false;
    }
    const uint8_t* bytes = static_cast<const uint8_t*>(spirv->GetBufferPointer());
    code.assign(bytes, bytes + spirv->GetBufferSize());
    return true;
}

}  // namespace gpu
