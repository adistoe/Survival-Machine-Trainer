//! The functions of the IL2CPP runtime, exported by `GameAssembly.dll`.

use std::ffi::{CStr, c_char, c_void};
use std::mem::transmute;
use std::sync::OnceLock;

use windows_sys::Win32::Foundation::FARPROC;
use windows_sys::Win32::System::LibraryLoader::{GetModuleHandleW, GetProcAddress};
use windows_sys::core::w;

use super::class::{Assembly, Class, FieldInfo, Image, Method, TypeInfo};
use super::object::Obj;

type Export = unsafe extern "system" fn() -> isize;

macro_rules! functions {
    (
        required { $($name:ident($($arg:ty),*) -> $ret:ty;)* }
        optional { $($extra:ident($($extra_arg:ty),*) $(-> $extra_ret:ty)?;)* }
    ) => {
        /// The runtime of the game. It may lack the optional functions.
        pub struct Api {
            $(pub $name: unsafe extern "C" fn($($arg),*) -> $ret,)*
            $(pub $extra: Option<unsafe extern "C" fn($($extra_arg),*) $(-> $extra_ret)?>,)*
        }

        impl Api {
            /// Looks up all functions. Returns the names of the missing ones if there are any.
            ///
            /// # Safety
            ///
            /// The functions must have the signatures of IL2CPP.
            pub unsafe fn load(find: impl Fn(&CStr) -> FARPROC) -> Result<Self, String> {
                let mut missing = Vec::new();
                $(
                    let $name = find(export_name(concat!("il2cpp_", stringify!($name), "\0")));
                    if $name.is_none() {
                        missing.push(concat!("il2cpp_", stringify!($name)));
                    }
                )*
                let load = || {
                    // SAFETY: The caller guarantees the signatures.
                    unsafe {
                        Some(Self {
                            $($name: transmute::<Export, unsafe extern "C" fn($($arg),*) -> $ret>(
                                $name?,
                            ),)*
                            $($extra: find(export_name(
                                concat!("il2cpp_", stringify!($extra), "\0"),
                            ))
                            .map(|function| transmute::<
                                Export,
                                unsafe extern "C" fn($($extra_arg),*) $(-> $extra_ret)?,
                            >(function)),)*
                        })
                    }
                };
                load().ok_or_else(|| missing.join(" "))
            }
        }
    };
}

fn export_name(name: &'static str) -> &'static CStr {
    CStr::from_bytes_with_nul(name.as_bytes()).unwrap_or_default()
}

functions! {
    required {
        domain_get() -> *mut c_void;
        domain_get_assemblies(*mut c_void, *mut usize) -> *const Assembly;
        assembly_get_image(Assembly) -> Image;
        image_get_class_count(Image) -> usize;
        image_get_class(Image, usize) -> Option<Class>;
        image_get_name(Image) -> *const c_char;
        class_get_name(Class) -> *const c_char;
        class_get_namespace(Class) -> *const c_char;
        class_get_parent(Class) -> Option<Class>;
        class_get_methods(Class, *mut *mut c_void) -> Option<Method>;
        class_get_type(Class) -> TypeInfo;
        class_from_type(TypeInfo) -> Option<Class>;
        class_is_valuetype(Class) -> bool;
        class_value_size(Class, *mut u32) -> i32;
        class_is_assignable_from(Class, Class) -> bool;
        class_get_fields(Class, *mut *mut c_void) -> Option<FieldInfo>;
        class_is_generic(Class) -> bool;
        class_get_declaring_type(Class) -> Option<Class>;
        class_get_field_from_name(Class, *const c_char) -> Option<FieldInfo>;
        method_get_name(Method) -> *const c_char;
        method_get_param_count(Method) -> u32;
        method_get_param(Method, u32) -> Option<TypeInfo>;
        method_get_param_name(Method, u32) -> *const c_char;
        method_get_flags(Method, *mut u32) -> u32;
        method_get_return_type(Method) -> Option<TypeInfo>;
        type_get_object(TypeInfo) -> Option<Obj>;
        type_get_name(TypeInfo) -> *const c_char;
        type_get_type(TypeInfo) -> i32;
        runtime_invoke(Method, *mut c_void, *mut *mut c_void, *mut Option<Obj>) -> Option<Obj>;
        object_get_class(Obj) -> Class;
        object_unbox(Obj) -> *mut c_void;
        object_new(Class) -> Option<Obj>;
        string_new(*const c_char) -> Option<Obj>;
        string_length(Obj) -> i32;
        string_chars(Obj) -> *const u16;
        array_length(Obj) -> u32;
        field_get_name(FieldInfo) -> *const c_char;
        field_get_type(FieldInfo) -> Option<TypeInfo>;
        field_get_offset(FieldInfo) -> usize;
        field_get_flags(FieldInfo) -> i32;
    }
    optional {
        gchandle_new(Obj, bool) -> usize;
        gchandle_free(usize);
        field_set_value_object(Obj, FieldInfo, Option<Obj>);
    }
}

pub(super) static API: OnceLock<Api> = OnceLock::new();

/// The runtime of the game. Everything in this module needs `connect` first.
pub(super) fn api() -> &'static Api {
    API.get().expect("not connected to the game")
}

/// Finds the runtime in the running game. Returns what is missing if that is not possible.
pub fn connect() -> Result<(), String> {
    if API.get().is_some() {
        return Ok(());
    }
    // SAFETY: The name is zero-terminated.
    let module = unsafe { GetModuleHandleW(w!("GameAssembly.dll")) };
    if module.is_null() {
        return Err("GameAssembly.dll".to_owned());
    }
    // SAFETY: The module stays loaded, and this is the runtime of Unity.
    let api = unsafe { Api::load(|name| GetProcAddress(module, name.as_ptr().cast())) }?;
    let _ = API.set(api);
    Ok(())
}
