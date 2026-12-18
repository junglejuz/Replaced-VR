#pragma once
#include <windows.h>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

struct Il2CppDomain;
struct Il2CppAssembly;
struct Il2CppImage;
struct Il2CppClass;
struct Il2CppType;
struct Il2CppObject {
    Il2CppClass* klass;
    void* monitor;
};
struct Il2CppArray {
    Il2CppObject obj;
    void* bounds;
    uintptr_t max_length;
};
struct Il2CppString {
    Il2CppObject obj;
    int32_t length;
    wchar_t chars[1];
};
struct FieldInfo;
struct MethodInfo {
    void* methodPointer;
    // Remaining layout varies by Unity version; always use IL2CPP C API functions!
};

namespace il2cpp {

using fn_domain_get                  = Il2CppDomain* (*)();
using fn_domain_get_assemblies       = const Il2CppAssembly** (*)(const Il2CppDomain*, size_t*);
using fn_assembly_get_image          = const Il2CppImage* (*)(const Il2CppAssembly*);
using fn_image_get_name              = const char* (*)(const Il2CppImage*);
using fn_class_from_name             = Il2CppClass* (*)(const Il2CppImage*, const char*, const char*);
using fn_class_get_name              = const char* (*)(Il2CppClass*);
using fn_class_get_namespace         = const char* (*)(Il2CppClass*);
using fn_class_get_methods           = const MethodInfo* (*)(Il2CppClass*, void**);
using fn_class_get_method_from_name  = const MethodInfo* (*)(Il2CppClass*, const char*, int);
using fn_class_get_fields            = FieldInfo* (*)(Il2CppClass*, void**);
using fn_class_get_field_from_name   = FieldInfo* (*)(Il2CppClass*, const char*);
using fn_class_value_size            = int32_t (*)(Il2CppClass*, uint32_t*);
using fn_class_instance_size         = int32_t (*)(Il2CppClass*);
using fn_field_get_name              = const char* (*)(FieldInfo*);
using fn_field_get_offset            = size_t (*)(FieldInfo*);
using fn_field_get_flags             = int (*)(FieldInfo*);
using fn_field_get_type              = const Il2CppType* (*)(FieldInfo*);
using fn_field_get_value             = void (*)(Il2CppObject*, FieldInfo*, void*);
using fn_field_set_value             = void (*)(Il2CppObject*, FieldInfo*, void*);
using fn_field_static_get_value      = void (*)(FieldInfo*, void*);
using fn_field_static_set_value      = void (*)(FieldInfo*, void*);
using fn_method_get_name             = const char* (*)(const MethodInfo*);
using fn_method_get_param_count      = uint32_t (*)(const MethodInfo*);
using fn_method_get_param            = const Il2CppType* (*)(const MethodInfo*, uint32_t);
using fn_method_get_param_name       = const char* (*)(const MethodInfo*, uint32_t);
using fn_method_get_return_type      = const Il2CppType* (*)(const MethodInfo*);
using fn_type_get_name               = char* (*)(const Il2CppType*);
using fn_class_get_type              = const Il2CppType* (*)(Il2CppClass*);
using fn_type_get_object             = Il2CppObject* (*)(const Il2CppType*);
using fn_free                        = void (*)(void*);
using fn_object_new                  = Il2CppObject* (*)(const Il2CppClass*);
using fn_object_unbox                = void* (*)(Il2CppObject*);
using fn_runtime_invoke              = Il2CppObject* (*)(const MethodInfo*, void*, void**, Il2CppObject**);
using fn_resolve_icall               = void* (*)(const char*);
using fn_thread_attach               = void* (*)(Il2CppDomain*);
using fn_gchandle_new                = uintptr_t (*)(Il2CppObject*, bool);
using fn_gchandle_free               = void (*)(uintptr_t);
using fn_string_new                  = Il2CppString* (*)(const char*);
using fn_array_new                   = Il2CppArray* (*)(Il2CppClass*, uintptr_t);

struct Api {
    HMODULE mod = nullptr;
    fn_domain_get domain_get = nullptr;
    fn_domain_get_assemblies domain_get_assemblies = nullptr;
    fn_assembly_get_image assembly_get_image = nullptr;
    fn_image_get_name image_get_name = nullptr;
    fn_class_from_name class_from_name = nullptr;
    fn_class_get_name class_get_name = nullptr;
    fn_class_get_namespace class_get_namespace = nullptr;
    fn_class_get_methods class_get_methods = nullptr;
    fn_class_get_method_from_name class_get_method_from_name = nullptr;
    fn_class_get_fields class_get_fields = nullptr;
    fn_class_get_field_from_name class_get_field_from_name = nullptr;
    fn_class_value_size class_value_size = nullptr;
    fn_class_instance_size class_instance_size = nullptr;
    fn_field_get_name field_get_name = nullptr;
    fn_field_get_offset field_get_offset = nullptr;
    fn_field_get_flags field_get_flags = nullptr;
    fn_field_get_type field_get_type = nullptr;
    fn_field_get_value field_get_value = nullptr;
    fn_field_set_value field_set_value = nullptr;
    fn_field_static_get_value field_static_get_value = nullptr;
    fn_field_static_set_value field_static_set_value = nullptr;
    fn_method_get_name method_get_name = nullptr;
    fn_method_get_param_count method_get_param_count = nullptr;
    fn_method_get_param method_get_param = nullptr;
    fn_method_get_param_name method_get_param_name = nullptr;
    fn_method_get_return_type method_get_return_type = nullptr;
    fn_type_get_name type_get_name = nullptr;
    fn_class_get_type class_get_type = nullptr;
    fn_type_get_object type_get_object = nullptr;
    fn_free free_mem = nullptr;
    fn_object_new object_new = nullptr;
    fn_object_unbox object_unbox = nullptr;
    fn_runtime_invoke runtime_invoke = nullptr;
    fn_resolve_icall resolve_icall = nullptr;
    fn_thread_attach thread_attach = nullptr;
    fn_gchandle_new gchandle_new = nullptr;
    fn_gchandle_free gchandle_free = nullptr;
    fn_string_new string_new = nullptr;
    fn_array_new array_new = nullptr;

    template <typename T>
    bool Load(T& out, const char* name) {
        out = reinterpret_cast<T>(GetProcAddress(mod, name));
        return out != nullptr;
    }

    bool Init(HMODULE gameAssembly) {
        mod = gameAssembly;
        if (!mod) return false;
        bool ok = true;
        ok &= Load(domain_get, "il2cpp_domain_get");
        ok &= Load(domain_get_assemblies, "il2cpp_domain_get_assemblies");
        ok &= Load(assembly_get_image, "il2cpp_assembly_get_image");
        ok &= Load(image_get_name, "il2cpp_image_get_name");
        ok &= Load(class_from_name, "il2cpp_class_from_name");
        ok &= Load(class_get_name, "il2cpp_class_get_name");
        ok &= Load(class_get_namespace, "il2cpp_class_get_namespace");
        ok &= Load(class_get_methods, "il2cpp_class_get_methods");
        ok &= Load(class_get_method_from_name, "il2cpp_class_get_method_from_name");
        ok &= Load(class_get_fields, "il2cpp_class_get_fields");
        ok &= Load(class_get_field_from_name, "il2cpp_class_get_field_from_name");
        ok &= Load(class_value_size, "il2cpp_class_value_size");
        ok &= Load(class_instance_size, "il2cpp_class_instance_size");
        ok &= Load(field_get_name, "il2cpp_field_get_name");
        ok &= Load(field_get_offset, "il2cpp_field_get_offset");
        ok &= Load(field_get_flags, "il2cpp_field_get_flags");
        ok &= Load(field_get_type, "il2cpp_field_get_type");
        ok &= Load(field_get_value, "il2cpp_field_get_value");
        ok &= Load(field_set_value, "il2cpp_field_set_value");
        ok &= Load(field_static_get_value, "il2cpp_field_static_get_value");
        ok &= Load(field_static_set_value, "il2cpp_field_static_set_value");
        ok &= Load(method_get_name, "il2cpp_method_get_name");
        ok &= Load(method_get_param_count, "il2cpp_method_get_param_count");
        ok &= Load(method_get_param, "il2cpp_method_get_param");
        ok &= Load(method_get_param_name, "il2cpp_method_get_param_name");
        ok &= Load(method_get_return_type, "il2cpp_method_get_return_type");
        ok &= Load(type_get_name, "il2cpp_type_get_name");
        Load(class_get_type, "il2cpp_class_get_type");
        Load(type_get_object, "il2cpp_type_get_object");
        Load(free_mem, "il2cpp_free");
        ok &= Load(object_new, "il2cpp_object_new");
        ok &= Load(object_unbox, "il2cpp_object_unbox");
        ok &= Load(runtime_invoke, "il2cpp_runtime_invoke");
        ok &= Load(resolve_icall, "il2cpp_resolve_icall");
        ok &= Load(thread_attach, "il2cpp_thread_attach");
        ok &= Load(gchandle_new, "il2cpp_gchandle_new");
        ok &= Load(gchandle_free, "il2cpp_gchandle_free");
        ok &= Load(string_new, "il2cpp_string_new");
        ok &= Load(array_new, "il2cpp_array_new");
        return ok;
    }

    const Il2CppImage* FindImage(const char* dllName) const {
        auto* dom = domain_get();
        if (!dom) return nullptr;
        size_t count = 0;
        const Il2CppAssembly** asms = domain_get_assemblies(dom, &count);
        for (size_t i = 0; i < count; i++) {
            const Il2CppImage* img = assembly_get_image(asms[i]);
            if (!img) continue;
            const char* n = image_get_name(img);
            if (n && _stricmp(n, dllName) == 0) return img;
        }
        return nullptr;
    }

    Il2CppClass* FindClass(const char* dllName, const char* ns, const char* name) const {
        const Il2CppImage* img = FindImage(dllName);
        if (!img) return nullptr;
        return class_from_name(img, ns ? ns : "", name);
    }

    std::string TypeName(const Il2CppType* t) const {
        if (!t || !type_get_name) return "?";
        char* s = type_get_name(t);
        if (!s) return "?";
        std::string res(s);
        if (free_mem) free_mem(s);
        return res;
    }

    std::string ToUtf8(Il2CppString* s) const {
        if (!s || s->length <= 0) return "";
        int needed = WideCharToMultiByte(CP_UTF8, 0, s->chars, s->length, nullptr, 0, nullptr, nullptr);
        if (needed <= 0) return "";
        std::string out(needed, '\0');
        WideCharToMultiByte(CP_UTF8, 0, s->chars, s->length, &out[0], needed, nullptr, nullptr);
        return out;
    }
};

} // namespace il2cpp
