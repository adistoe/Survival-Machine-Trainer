//! Objects of the game.

use std::ffi::{CString, c_void};
use std::marker::PhantomData;
use std::ptr::{NonNull, null_mut};
use std::slice;

use super::api::api;
use super::class::{Class, FieldInfo};
use super::scene::{classes, log_once};
use super::{Error, Result};
use crate::log;

/// An object of the game, see the conditions in the module.
#[derive(Clone, Copy, Debug, PartialEq, Eq, PartialOrd, Ord, Hash)]
#[repr(transparent)]
pub struct Obj(NonNull<c_void>);

// SAFETY: Other threads only keep and compare the address, see the conditions in the module.
unsafe impl Send for Obj {}
// SAFETY: See above; sharing it only shares the address.
unsafe impl Sync for Obj {}

/// Values that the game stores as they are.
///
/// # Safety
///
/// The type must have the layout of the one in the game.
pub unsafe trait Plain: Copy {}

macro_rules! plain {
    ($($type:ty),*) => {
        $(
            // SAFETY: C# has the same type.
            unsafe impl Plain for $type {}
        )*
    };
}

plain!(
    bool,
    u8,
    i32,
    u32,
    i64,
    u64,
    f32,
    f64,
    [f32; 3],
    Option<Obj>
);

/// An argument for a method: an object or a pointer to a value.
#[derive(Clone, Copy)]
pub struct Arg<'a>(*mut c_void, PhantomData<&'a ()>);

impl<'a> Arg<'a> {
    pub const NULL: Arg<'static> = Arg(null_mut(), PhantomData);

    /// The place for an output.
    pub fn out<T: Plain>(value: &'a mut T) -> Self {
        Self((&raw mut *value).cast(), PhantomData)
    }

    /// The bytes of a structure.
    pub fn structure(bytes: &'a mut [u8]) -> Self {
        Self(bytes.as_mut_ptr().cast(), PhantomData)
    }

    pub(super) fn as_ptr(self) -> *mut c_void {
        self.0
    }
}

impl From<Obj> for Arg<'_> {
    fn from(object: Obj) -> Self {
        Self(object.0.as_ptr(), PhantomData)
    }
}

impl From<Option<Obj>> for Arg<'_> {
    fn from(object: Option<Obj>) -> Self {
        object.map_or(Arg::NULL, Self::from)
    }
}

impl<'a, T: Plain> From<&'a T> for Arg<'a> {
    fn from(value: &'a T) -> Self {
        Self((&raw const *value).cast_mut().cast(), PhantomData)
    }
}

/// A field of an object.
#[derive(Clone, Copy)]
pub struct Field<T>(NonNull<T>);

impl<T: Plain> Field<T> {
    pub fn get(self) -> T {
        // SAFETY: The field belongs to an object that exists, see the conditions in the module.
        unsafe { self.0.read_unaligned() }
    }

    pub fn set(self, value: T) {
        // SAFETY: See `get`.
        unsafe { self.0.write_unaligned(value) };
    }
}

/// A new text of the game.
pub fn new_text(text: &str) -> Option<Obj> {
    let text = CString::new(text).ok()?;
    // SAFETY: The text is zero-terminated and copied.
    unsafe { (api().string_new)(text.as_ptr()) }
}

impl Obj {
    /// An object that is only good for comparing.
    pub fn invented(address: usize) -> Option<Self> {
        NonNull::new(address as *mut c_void).map(Self)
    }

    pub fn class(self) -> Class {
        // SAFETY: The object exists, see the conditions in the module.
        unsafe { (api().object_get_class)(self) }
    }

    /// Whether the object has this class or one that is derived from it.
    pub fn is_kind(self, name: &str) -> bool {
        self.class()
            .with_parents()
            .any(|class| class.name() == name)
    }

    /// The data of a boxed structure, to call its methods.
    pub fn data(self) -> Arg<'static> {
        // SAFETY: The object exists.
        Arg(unsafe { (api().object_unbox)(self) }, PhantomData)
    }

    /// The value in a box. The type must be that of the value.
    pub fn unbox<T: Plain>(self) -> T {
        // SAFETY: The caller knows the type.
        unsafe { self.data().0.cast::<T>().read_unaligned() }
    }

    /// The bytes of a boxed structure.
    pub fn unbox_bytes(self) -> Vec<u8> {
        let size = self.class().value_size();
        // SAFETY: The box contains a value of this size.
        unsafe { slice::from_raw_parts(self.data().0.cast::<u8>(), size) }.to_vec()
    }

    /// The content of a text object.
    pub fn text(self) -> String {
        // SAFETY: The object is a text, and the length is that of its characters.
        unsafe {
            let len = usize::try_from((api().string_length)(self)).unwrap_or(0);
            let chars = (api().string_chars)(self);
            if chars.is_null() || len == 0 {
                return String::new();
            }
            String::from_utf16_lossy(slice::from_raw_parts(chars, len))
        }
    }

    /// Calls a method of the object by its name and number of parameters.
    pub fn call(self, name: &str, args: &[Arg<'_>]) -> Result<Option<Self>> {
        let class = self.class();
        let method = class
            .method(name, args.len())
            .ok_or_else(|| Error(format!("missing method: {name} on {}", class.full_name())))?;
        method.call(self, args)
    }

    /// The result of a method without parameters, `None` also if it failed.
    pub fn get(self, name: &str) -> Option<Self> {
        self.call(name, &[]).ok().flatten()
    }

    /// Like `get` for a value.
    pub fn value<T: Plain>(self, name: &str) -> Option<T> {
        self.get(name).map(Self::unbox)
    }

    /// Like `get` for a yes or no; false if it failed.
    pub fn is(self, name: &str) -> bool {
        self.value(name).unwrap_or(false)
    }

    /// Like `get` for a text; empty if it failed.
    pub fn text_of(self, name: &str) -> String {
        self.get(name).map(Self::text).unwrap_or_default()
    }

    /// Like `get` for a list; empty if it failed.
    pub fn items_of(self, name: &str) -> Vec<Self> {
        self.get(name).map(Self::items).unwrap_or_default()
    }

    /// Calls a setter with a yes or no.
    pub fn set(self, setter: &str, on: bool) {
        match self.class().method(setter, 1) {
            // An exception is already in the log.
            Some(method) => drop(method.call(self, &[(&on).into()])),
            None => log_once(&format!("method not found: {setter}")),
        }
    }

    /// The entries of an array or any kind of list, without empty ones.
    pub fn items(self) -> Vec<Self> {
        const ARRAY_DATA: usize = 0x20;
        const MOST: i32 = 100_000;
        let class = self.class();
        if class.name().contains("[]") {
            // SAFETY: Arrays of objects have their entries behind a header of fixed size.
            let entries = unsafe {
                let len = (api().array_length)(self) as usize;
                slice::from_raw_parts(
                    self.0.byte_add(ARRAY_DATA).cast::<Option<Self>>().as_ptr(),
                    len,
                )
            };
            return entries.iter().flatten().copied().collect();
        }
        let count = class.method_by_suffix("get_Count", 0);
        let item = class.method_by_suffix("get_Item", 1);
        let (Some(count), Some(item)) = (count, item) else {
            let array = class.method("ToArray", 0);
            if array.is_none() {
                log!("Unknown list type {}", class.full_name());
            }
            let array = array.and_then(|method| method.call(self, &[]).ok().flatten());
            return array.map(Self::items).unwrap_or_default();
        };
        let count = count.call(self, &[]).ok().flatten();
        let count = count.map_or(0, Self::unbox::<i32>).min(MOST);
        (0..count)
            .filter_map(|index| item.call(self, &[(&index).into()]).ok().flatten())
            .collect()
    }

    /// A field by its name. The type must be that of the field.
    pub fn field<T: Plain>(self, name: &str) -> Option<Field<T>> {
        let field = self.class().field(name)?;
        // SAFETY: The offset is inside the object.
        Some(Field(unsafe { self.0.byte_add(field.offset()) }.cast()))
    }

    /// The value of a field of the class. The type must be that of the field.
    pub fn read<T: Plain>(self, field: FieldInfo) -> T {
        // SAFETY: The offset is inside the object.
        Field(unsafe { self.0.byte_add(field.offset()) }.cast()).get()
    }

    /// The object in a field, `None` also if there is no such field.
    pub fn object(self, name: &str) -> Option<Self> {
        self.field::<Option<Self>>(name)?.get()
    }

    /// Changes a reference in a field, so that the garbage collector knows about it.
    pub fn set_object(self, name: &str, value: Option<Self>) {
        let Some(info) = self.class().field(name) else {
            return;
        };
        if let Some(set) = api().field_set_value_object {
            // SAFETY: The field belongs to the class of the object.
            unsafe { set(self, info, value) };
        } else if let Some(field) = self.field(name) {
            field.set(value);
        }
    }

    /// Whether Unity has not destroyed the object yet.
    pub fn is_alive(self) -> bool {
        self.field::<u64>("m_CachedPtr")
            .is_some_and(|pointer| pointer.get() != 0)
    }

    /// The name of a Unity object.
    pub fn name(self) -> String {
        let method = classes()
            .ok()
            .and_then(|classes| classes.unity_object.method("get_name", 0));
        let name = method.and_then(|method| method.call(self, &[]).ok().flatten());
        name.map(Self::text).unwrap_or_default()
    }
}
