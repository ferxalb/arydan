// The declarations of parts.h, and the same calls as client.c.
const EryTrap = extern struct { code: u32, start: u32, end: u32, module: u32 };
extern fn ery_checksum(bytes: [*]const u8, count: usize, result: *u32) EryTrap;
extern fn ery_increase(values: [*]i32, count: usize, by: i32) EryTrap;
extern fn ery_primes(below: u64, result: *u64) EryTrap;
extern fn ery_request(bytes: [*]const u8, count: usize, places: [*]u64, places_count: usize, result: *u8) EryTrap;
pub fn main() u8 {
    const text = "GET /health HTTP/1.1\r\nHost: a\r\n\r\n";
    var sum: u32 = 0;
    var count: u64 = 0;
    var status: u8 = 9;
    var places = [3]u64{ 0, 0, 0 };
    if (ery_checksum("Wikipedia", 9, &sum).code != 0 or sum != 0x11e60398) return 1;
    if (ery_primes(1000, &count).code != 0 or count != 168) return 2;
    if (ery_request(text, text.len, &places, 3, &status).code != 0 or status != 0) return 3;
    if (places[1] - places[0] != 7 or text[places[0] + 6] != 'h') return 4;
    var values = [4]i32{ 1, 2, 2147483647, 4 };
    const t = ery_increase(&values, 4, 1);
    if (t.code != 401 or t.module != 0 or values[0] != 2 or values[3] != 4) return 5;
    return 0;
}
