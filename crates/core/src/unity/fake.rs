//! Invented classes behind the functions of IL2CPP that the lookups need.

use std::ffi::{CStr, CString, c_char, c_void};
use std::mem::transmute;
use std::ptr::null;

use windows_sys::Win32::Foundation::FARPROC;

use super::api::{API, Api};
use super::class::{Class, FieldInfo, Method, TypeInfo};
use super::object::Obj;

pub struct FakeMethod {
    name: CString,
    params: Vec<Class>,
}

struct FakeField {
    name: CString,
    offset: usize,
}

/// A class that lives until the end of the tests. Types and classes are the same thing here.
struct FakeClass {
    name: CString,
    namespace: CString,
    parent: Option<Class>,
    methods: Vec<FakeMethod>,
    fields: Vec<FakeField>,
}

#[repr(C)]
pub struct FakeObject {
    pub class: Class,
    pub speed: f32,
    pub count: i32,
}

fn text(text: &str) -> CString {
    CString::new(text).unwrap()
}

/// Creates a class with fields and methods.
pub fn class(
    name: &str,
    namespace: &str,
    parent: Option<Class>,
    fields: &[(&str, usize)],
    methods: &[(&str, &[Class])],
) -> Class {
    install();
    let class = Box::new(FakeClass {
        name: text(name),
        namespace: text(namespace),
        parent,
        methods: methods
            .iter()
            .map(|&(name, params)| FakeMethod {
                name: text(name),
                params: params.to_vec(),
            })
            .collect(),
        fields: fields
            .iter()
            .map(|&(name, offset)| FakeField {
                name: text(name),
                offset,
            })
            .collect(),
    });
    // SAFETY: `Class` is a pointer that is never null.
    unsafe { transmute::<&FakeClass, Class>(Box::leak(class)) }
}

/// The nth method of an invented class.
pub fn method(class: Class, index: usize) -> Method {
    // SAFETY: `Method` is a pointer that is never null.
    unsafe { transmute::<&FakeMethod, Method>(&get(class).methods[index]) }
}

/// An object that lives until the end of the tests.
pub fn object(class: Class, speed: f32, count: i32) -> (Obj, *mut FakeObject) {
    let object = Box::into_raw(Box::new(FakeObject {
        class,
        speed,
        count,
    }));
    (Obj::invented(object as usize).unwrap(), object)
}

fn get(class: Class) -> &'static FakeClass {
    // SAFETY: All classes in the tests come from `class`.
    unsafe { transmute::<Class, &FakeClass>(class) }
}

fn get_method(method: Method) -> &'static FakeMethod {
    // SAFETY: All methods in the tests belong to classes from `class`.
    unsafe { transmute::<Method, &FakeMethod>(method) }
}

extern "C" fn class_get_name(class: Class) -> *const c_char {
    get(class).name.as_ptr()
}

extern "C" fn class_get_namespace(class: Class) -> *const c_char {
    get(class).namespace.as_ptr()
}

extern "C" fn class_get_parent(class: Class) -> Option<Class> {
    get(class).parent
}

extern "C" fn class_from_type(info: TypeInfo) -> Option<Class> {
    // SAFETY: Types and classes are the same thing here.
    Some(unsafe { transmute::<TypeInfo, Class>(info) })
}

unsafe extern "C" fn object_get_class(object: Obj) -> Class {
    // SAFETY: All objects in the tests come from `object`.
    unsafe { transmute::<Obj, &FakeObject>(object) }.class
}

unsafe extern "C" fn class_get_methods(class: Class, at: *mut *mut c_void) -> Option<Method> {
    // SAFETY: The position belongs to the caller; it holds the next number.
    let index = unsafe {
        let index = (*at) as usize;
        *at = (index + 1) as *mut c_void;
        index
    };
    (index < get(class).methods.len()).then(|| method(class, index))
}

extern "C" fn method_get_name(method: Method) -> *const c_char {
    get_method(method).name.as_ptr()
}

extern "C" fn method_get_param_count(method: Method) -> u32 {
    get_method(method).params.len() as u32
}

extern "C" fn method_get_param(method: Method, index: u32) -> Option<TypeInfo> {
    let class = get_method(method).params[index as usize];
    // SAFETY: Types and classes are the same thing here.
    Some(unsafe { transmute::<Class, TypeInfo>(class) })
}

unsafe extern "C" fn class_get_field_from_name(
    class: Class,
    name: *const c_char,
) -> Option<FieldInfo> {
    // SAFETY: The name is zero-terminated.
    let name = unsafe { CStr::from_ptr(name) };
    let field = get(class)
        .fields
        .iter()
        .find(|field| *field.name == *name)?;
    // SAFETY: `FieldInfo` is a pointer that is never null.
    Some(unsafe { transmute::<&FakeField, FieldInfo>(field) })
}

extern "C" fn field_get_offset(field: FieldInfo) -> usize {
    // SAFETY: All fields in the tests belong to classes from `class`.
    unsafe { transmute::<FieldInfo, &FakeField>(field) }.offset
}

extern "C" fn unexpected() {
    unreachable!("this function has no fake");
}

fn find(name: &CStr) -> FARPROC {
    let function: *const () = match name.to_str().unwrap_or_default() {
        "il2cpp_class_get_name" => class_get_name as *const (),
        "il2cpp_class_get_namespace" => class_get_namespace as *const (),
        "il2cpp_class_get_parent" => class_get_parent as *const (),
        "il2cpp_class_from_type" => class_from_type as *const (),
        "il2cpp_object_get_class" => object_get_class as *const (),
        "il2cpp_class_get_methods" => class_get_methods as *const (),
        "il2cpp_method_get_name" => method_get_name as *const (),
        "il2cpp_method_get_param_count" => method_get_param_count as *const (),
        "il2cpp_method_get_param" => method_get_param as *const (),
        "il2cpp_class_get_field_from_name" => class_get_field_from_name as *const (),
        "il2cpp_field_get_offset" => field_get_offset as *const (),
        "il2cpp_gchandle_new" | "il2cpp_gchandle_free" | "il2cpp_field_set_value_object" => null(),
        _ => unexpected as *const (),
    };
    // SAFETY: These are functions, and null is `None`.
    unsafe { transmute::<*const (), FARPROC>(function) }
}

fn install() {
    // SAFETY: The functions above have the signatures of IL2CPP; the others are never used.
    API.get_or_init(|| unsafe { Api::load(find) }.ok().unwrap());
}

mod tests {
    use super::*;

    struct Classes {
        base: Class,
        class: Class,
    }

    /// Overloads like those of the inventory system of the game
    fn classes() -> Classes {
        let plain = |name| class(name, "", None, &[], &[]);
        let (string, number, flag) = (plain("String"), plain("Int32"), plain("Boolean"));
        let base = class(
            "Collection",
            "Game.Items",
            None,
            &[],
            &[
                ("Add", &[string]),
                ("Clear", &[]),
                ("System.Collections.IList.get_Count", &[]),
            ],
        );
        let class = class(
            "Storage",
            "",
            Some(base),
            &[],
            &[
                ("Add", &[number, flag, flag]),
                ("Add", &[number, flag]),
                ("Clear", &[flag]),
            ],
        );
        Classes { base, class }
    }

    #[test]
    fn class_names() {
        let Classes { base, class } = classes();
        assert_eq!(base.full_name(), "Game.Items.Collection");
        assert_eq!(class.full_name(), "Storage");
    }

    #[test]
    fn methods() {
        let Classes { base, class } = classes();
        assert_eq!(class.method("Add", 2), Some(method(class, 1)));
        assert_eq!(class.method("Add", 1), Some(method(base, 0)));
        assert_eq!(class.method("Clear", 0), Some(method(base, 1)));
        assert_eq!(
            class.method_with("Add", &["Int32", "Boolean"]),
            Some(method(class, 1))
        );
        assert_eq!(class.method_with("Add", &["String", "Boolean"]), None);
        assert_eq!(class.method("get_Count", 0), None);
        assert_eq!(
            class.method_by_suffix("get_Count", 0),
            Some(method(base, 2))
        );
    }

    #[test]
    fn fewest_parameters() {
        let Classes { base, class } = classes();
        let find = |types: &[&str]| class.method_prefix("Add", types);
        assert_eq!(find(&["Int32"]), Some(method(class, 1)));
        assert_eq!(
            find(&["Int32", "Boolean", "Boolean"]),
            Some(method(class, 0))
        );
        assert_eq!(find(&["String"]), Some(method(base, 0)));
        assert_eq!(find(&["Boolean"]), None);
    }

    #[test]
    fn kinds() {
        let (object, _) = object(classes().class, 0.0, 0);
        assert!(object.is_kind("Storage"));
        assert!(object.is_kind("Collection"));
        assert!(!object.is_kind("String"));
    }
}
