//! Classes, methods and fields.

use std::ffi::{CStr, CString, c_char, c_void};
use std::ptr::{NonNull, null_mut};
use std::{iter, slice};

use super::api::api;
use super::object::{Arg, Obj};
use super::{Error, Result};
use crate::log;

const STATIC: u32 = 0x10;
const VIRTUAL: u32 = 0x40;

macro_rules! handles {
    ($($(#[$doc:meta])* $name:ident,)*) => {
        $(
            $(#[$doc])*
            #[derive(Clone, Copy, Debug, PartialEq, Eq, Hash)]
            #[repr(transparent)]
            pub struct $name(NonNull<c_void>);

            // SAFETY: The metadata of the game never changes and stays valid.
            unsafe impl Send for $name {}
            // SAFETY: See above.
            unsafe impl Sync for $name {}
        )*
    };
}

handles! {
    Assembly,
    /// The classes of an assembly.
    Image,
    Class,
    Method,
    FieldInfo,
    TypeInfo,
}

/// A name in the metadata of the game.
///
/// # Safety
///
/// The text must be null or zero-terminated and stay valid.
unsafe fn name(text: *const c_char) -> &'static str {
    if text.is_null() {
        return "";
    }
    // SAFETY: The caller guarantees a valid text.
    unsafe { CStr::from_ptr(text) }.to_str().unwrap_or_default()
}

/// The images of all loaded assemblies.
pub fn images() -> impl Iterator<Item = Image> {
    let mut count = 0;
    // SAFETY: The list has as many entries as the runtime says and stays valid.
    let assemblies = unsafe {
        let list = (api().domain_get_assemblies)((api().domain_get)(), &mut count);
        if list.is_null() {
            &[]
        } else {
            slice::from_raw_parts(list, count)
        }
    };
    // SAFETY: The assembly comes from the runtime.
    let image = |&assembly| unsafe { (api().assembly_get_image)(assembly) };
    assemblies.iter().map(image)
}

impl Image {
    pub fn name(self) -> &'static str {
        // SAFETY: The image comes from the runtime.
        unsafe { name((api().image_get_name)(self)) }
    }

    pub fn classes(self) -> impl Iterator<Item = Class> {
        // SAFETY: The image comes from the runtime, and the numbers are below its count.
        unsafe {
            let count = (api().image_get_class_count)(self);
            (0..count).filter_map(move |index| (api().image_get_class)(self, index))
        }
    }
}

impl Class {
    /// Finds a class in all loaded assemblies whose namespace starts with the given one. A class
    /// directly in it comes first.
    pub fn find(namespace: &str, name: &str) -> Option<Self> {
        let mut fallback = None;
        for class in images().flat_map(Image::classes) {
            if class.name() != name {
                continue;
            }
            if namespace.is_empty() || class.namespace() == namespace {
                return Some(class);
            }
            if class.namespace().starts_with(namespace) {
                fallback = fallback.or(Some(class));
            }
        }
        fallback
    }

    pub fn name(self) -> &'static str {
        // SAFETY: The class comes from the runtime.
        unsafe { name((api().class_get_name)(self)) }
    }

    pub fn namespace(self) -> &'static str {
        // SAFETY: The class comes from the runtime.
        unsafe { name((api().class_get_namespace)(self)) }
    }

    /// The name with its namespace.
    pub fn full_name(self) -> String {
        match self.namespace() {
            "" => self.name().to_owned(),
            namespace => format!("{namespace}.{}", self.name()),
        }
    }

    pub fn parent(self) -> Option<Self> {
        // SAFETY: The class comes from the runtime.
        unsafe { (api().class_get_parent)(self) }
    }

    /// The class and its base classes.
    pub fn with_parents(self) -> impl Iterator<Item = Self> {
        iter::successors(Some(self), |class| class.parent())
    }

    /// The classes around a nested class, starting with itself.
    pub fn with_outer(self) -> impl Iterator<Item = Self> {
        // SAFETY: The class comes from the runtime.
        iter::successors(Some(self), |&class| unsafe {
            (api().class_get_declaring_type)(class)
        })
    }

    /// The methods without those of the base classes.
    pub fn methods(self) -> impl Iterator<Item = Method> {
        let mut position = null_mut();
        // SAFETY: The class comes from the runtime, which keeps its position in the variable.
        iter::from_fn(move || unsafe { (api().class_get_methods)(self, &mut position) })
    }

    /// The fields without those of the base classes.
    pub fn fields(self) -> impl Iterator<Item = FieldInfo> {
        let mut position = null_mut();
        // SAFETY: See `methods`.
        iter::from_fn(move || unsafe { (api().class_get_fields)(self, &mut position) })
    }

    pub fn field(self, name: &str) -> Option<FieldInfo> {
        let name = CString::new(name).ok()?;
        // SAFETY: The class comes from the runtime and the name is zero-terminated.
        self.with_parents()
            .find_map(|class| unsafe { (api().class_get_field_from_name)(class, name.as_ptr()) })
    }

    pub fn is_value_type(self) -> bool {
        // SAFETY: The class comes from the runtime.
        unsafe { (api().class_is_valuetype)(self) }
    }

    pub fn is_generic(self) -> bool {
        // SAFETY: The class comes from the runtime.
        unsafe { (api().class_is_generic)(self) }
    }

    /// The size of a structure.
    pub fn value_size(self) -> usize {
        let mut align = 0;
        // SAFETY: The class comes from the runtime.
        let size = unsafe { (api().class_value_size)(self, &mut align) };
        size.try_into().unwrap_or(0)
    }

    pub fn is_assignable_from(self, other: Self) -> bool {
        // SAFETY: The classes come from the runtime.
        unsafe { (api().class_is_assignable_from)(self, other) }
    }

    /// The `System.Type` of the class.
    pub fn type_object(self) -> Option<Obj> {
        // SAFETY: The class comes from the runtime.
        unsafe { (api().type_get_object)((api().class_get_type)(self)) }
    }

    /// A new object, without calling a constructor.
    pub fn new_object(self) -> Option<Obj> {
        // SAFETY: The class comes from the runtime.
        unsafe { (api().object_new)(self) }
    }

    /// Finds a method in the class and its base classes, the most derived one first.
    fn find_method(self, fits: impl Fn(Method) -> bool) -> Option<Method> {
        self.with_parents()
            .flat_map(Self::methods)
            .find(|&method| fits(method))
    }

    /// A method with this number of parameters.
    pub fn method(self, name: &str, params: usize) -> Option<Method> {
        self.find_method(|method| method.name() == name && method.param_count() == params)
    }

    /// A method with exactly these types of parameters.
    pub fn method_with(self, name: &str, types: &[&str]) -> Option<Method> {
        self.find_method(|method| {
            method.name() == name
                && method.param_count() == types.len()
                && method.starts_with_types(types)
        })
    }

    /// A method by the end of its name, as interfaces are implemented with their full name.
    pub fn method_by_suffix(self, suffix: &str, params: usize) -> Option<Method> {
        self.find_method(|method| method.name().ends_with(suffix) && method.param_count() == params)
    }

    /// A method that starts with these types of parameters. More (optional) ones are allowed; the
    /// overload with the fewest is preferred, and the most derived class wins.
    pub fn method_prefix(self, name: &str, types: &[&str]) -> Option<Method> {
        self.with_parents().find_map(|class| {
            class
                .methods()
                .filter(|method| method.name() == name && method.starts_with_types(types))
                .min_by_key(|method| method.param_count())
        })
    }
}

impl Method {
    pub fn name(self) -> &'static str {
        // SAFETY: The method comes from the runtime.
        unsafe { name((api().method_get_name)(self)) }
    }

    pub fn param_count(self) -> usize {
        // SAFETY: The method comes from the runtime.
        unsafe { (api().method_get_param_count)(self) as usize }
    }

    pub fn param(self, index: usize) -> Option<TypeInfo> {
        if index >= self.param_count() {
            return None;
        }
        // SAFETY: The method comes from the runtime and has this parameter.
        unsafe { (api().method_get_param)(self, index as u32) }
    }

    pub fn param_name(self, index: usize) -> &'static str {
        // SAFETY: See `param`.
        unsafe { name((api().method_get_param_name)(self, index as u32)) }
    }

    pub fn return_type(self) -> Option<TypeInfo> {
        // SAFETY: The method comes from the runtime.
        unsafe { (api().method_get_return_type)(self) }
    }

    fn flags(self) -> u32 {
        let mut more = 0;
        // SAFETY: The method comes from the runtime.
        unsafe { (api().method_get_flags)(self, &mut more) }
    }

    pub fn is_static(self) -> bool {
        self.flags() & STATIC != 0
    }

    pub fn is_virtual(self) -> bool {
        self.flags() & VIRTUAL != 0
    }

    fn starts_with_types(self, types: &[&str]) -> bool {
        types.iter().enumerate().all(|(index, &name)| {
            let class = self.param(index).and_then(TypeInfo::class);
            class.is_some_and(|class| class.name() == name)
        })
    }

    /// Calls the method. `this` is the object, the data of a structure or `Arg::NULL` for a static
    /// method. The arguments must fit the parameters. Exceptions of the game become errors.
    pub fn call(self, this: impl Into<Arg<'static>>, args: &[Arg<'_>]) -> Result<Option<Obj>> {
        let mut args: Vec<*mut c_void> = args.iter().map(|arg| arg.as_ptr()).collect();
        let mut exception = None;
        // SAFETY: The callers look up methods by their parameters and pass matching arguments.
        let result = unsafe {
            (api().runtime_invoke)(
                self,
                this.into().as_ptr(),
                args.as_mut_ptr(),
                &mut exception,
            )
        };
        let Some(exception) = exception else {
            return Ok(result);
        };
        let error = Error(format!("{} -> {}", self.name(), exception_text(exception)));
        log!("Exception: {error}");
        Err(error)
    }

    /// Calls a method found by `method_prefix`. Missing parameters get null, zero or false.
    pub fn call_prefix(
        self,
        this: impl Into<Arg<'static>>,
        args: &[Arg<'_>],
    ) -> Result<Option<Obj>> {
        const LARGEST: usize = 64;
        let count = self.param_count();
        let mut zeros = vec![[0_u8; LARGEST]; count.saturating_sub(args.len())];
        let mut all = args.to_vec();
        for (index, zero) in (args.len()..count).zip(&mut zeros) {
            let class = self.param(index).and_then(TypeInfo::class);
            all.push(if class.is_some_and(Class::is_value_type) {
                Arg::structure(zero)
            } else {
                Arg::NULL
            });
        }
        self.call(this, &all)
    }
}

fn exception_text(exception: Obj) -> String {
    let class = exception.class();
    let mut text = class.full_name();
    let Some(get_message) = class.method("get_Message", 0) else {
        return text;
    };
    let mut error = None;
    // SAFETY: The method has no parameters.
    let message = unsafe {
        (api().runtime_invoke)(
            get_message,
            Arg::from(exception).as_ptr(),
            null_mut(),
            &mut error,
        )
    };
    if let (None, Some(message)) = (error, message) {
        text += ": ";
        text += &message.text();
    }
    text
}

impl FieldInfo {
    pub fn name(self) -> &'static str {
        // SAFETY: The field comes from the runtime.
        unsafe { name((api().field_get_name)(self)) }
    }

    pub fn type_info(self) -> Option<TypeInfo> {
        // SAFETY: The field comes from the runtime.
        unsafe { (api().field_get_type)(self) }
    }

    /// The position in an object.
    pub fn offset(self) -> usize {
        // SAFETY: The field comes from the runtime.
        unsafe { (api().field_get_offset)(self) }
    }

    pub fn is_static(self) -> bool {
        // SAFETY: The field comes from the runtime.
        unsafe { (api().field_get_flags)(self) as u32 & STATIC != 0 }
    }
}

/// Kinds of types that can be read, as in the metadata of IL2CPP.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Kind {
    Bool,
    Int,
    Uint,
    Float,
    Text,
    /// A reference to another object
    Object,
    Other,
}

impl TypeInfo {
    pub fn class(self) -> Option<Class> {
        // SAFETY: The type comes from the runtime.
        unsafe { (api().class_from_type)(self) }
    }

    pub fn name(self) -> &'static str {
        // SAFETY: The type comes from the runtime, which never frees the text.
        unsafe { name((api().type_get_name)(self)) }
    }

    pub fn kind(self) -> Kind {
        // SAFETY: The type comes from the runtime.
        match unsafe { (api().type_get_type)(self) } {
            0x02 => Kind::Bool,
            0x08 => Kind::Int,
            0x09 => Kind::Uint,
            0x0c => Kind::Float,
            0x0e => Kind::Text,
            // Class, array, object and list array
            0x12 | 0x14 | 0x1c | 0x1d => Kind::Object,
            // Generic
            0x15 if self.class().is_some_and(|class| !class.is_value_type()) => Kind::Object,
            _ => Kind::Other,
        }
    }
}
