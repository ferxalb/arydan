// The declarations of parts.h, and the same calls as client.c.
#[repr(C)]
#[derive(Clone, Copy)]
struct EryTrap {
    code: u32,
    start: u32,
    end: u32,
    module: u32,
}
extern "C" {
    fn ery_checksum(bytes: *const u8, count: usize, result: *mut u32) -> EryTrap;
    fn ery_increase(values: *mut i32, count: usize, by: i32) -> EryTrap;
    fn ery_primes(below: u64, result: *mut u64) -> EryTrap;
    fn ery_request(
        bytes: *const u8, count: usize, places: *mut u64, places_count: usize, result: *mut u8,
    ) -> EryTrap;
}
fn increase(values: &mut [i32], by: i32) -> Result<(), EryTrap> {
    let t = unsafe { ery_increase(values.as_mut_ptr(), values.len(), by) };
    if t.code == 0 { Ok(()) } else { Err(t) }
}
fn main() {
    let text = b"GET /health HTTP/1.1\r\nHost: a\r\n\r\n";
    let (mut sum, mut count, mut status, mut places) = (0u32, 0u64, 9u8, [0u64; 3]);
    unsafe {
        assert_eq!(ery_checksum(b"Wikipedia".as_ptr(), 9, &mut sum).code, 0);
        assert_eq!(ery_primes(1000, &mut count).code, 0);
        let t = ery_request(text.as_ptr(), text.len(), places.as_mut_ptr(), 3, &mut status);
        assert_eq!(t.code, 0);
    }
    assert_eq!((sum, count, status), (0x11e60398, 168, 0));
    assert_eq!(&text[places[0] as usize..places[1] as usize], b"/health");
    let mut values = [1, 2, i32::MAX, 4];
    let t = increase(&mut values, 1).err().unwrap();
    assert!(t.code == 401 && t.start < t.end && t.module == 0);
    assert_eq!(values, [2, 3, i32::MAX, 4]);
    assert!(increase(&mut values[..2], -2).is_ok() && values[1] == 1);
    println!("ok");
}
