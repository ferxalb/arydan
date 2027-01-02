/* Conformance tests for Erydan 0.14.0 Backend Development Core:
   character literals, std::text extensions, std::json RFC 8259 codec,
   std::http incremental & chunked parsing / routing / streaming responses,
   std::web middleware/error helpers, and std::netx contract enforcement. */
#include "ir/internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define REQUIRE(x)                                                             \
  do {                                                                         \
    if (!(x)) {                                                                \
      fprintf(stderr, "backend_core failed line %d: %s\n", __LINE__, #x);      \
      exit(1);                                                                 \
    }                                                                          \
  } while (0)
static Program *build(const char *src, Error *e) {
  *e = (Error){0};
  return compile((const unsigned char *)src, strlen(src), e);
}
static uint64_t run_ok(const char *src) {
  Error e;
  Program *p = build(src, &e);
  if (!p) {
    fprintf(stderr, "compile failed E%u %u..%u: %s\n%s\n", e.code, e.at.start,
            e.at.end, e.message, src);
    exit(1);
  }
  uint64_t v = 0;
  if (!evaluate(p, &v, &e)) {
    fprintf(stderr, "eval failed E%u %u..%u: %s\n%s\n", e.code, e.at.start,
            e.at.end, e.message, src);
    exit(1);
  }
  release(p);
  return v;
}
static void reject_compile(const char *src, unsigned code) {
  Error e;
  Program *p = build(src, &e);
  if (p) {
    release(p);
    fprintf(stderr, "expected E%u but compiled:\n%s\n", code, src);
    exit(1);
  }
  REQUIRE(e.code == code);
}
static void test_char_literals(void) {
  REQUIRE(run_ok("fn main()->u64{let c:u8='A' cast(u64,c)}") == 65);
  REQUIRE(run_ok("fn main()->u64{let a='\\r' let b='\\n' let c='\\t' "
                 "let d='\\0' let e='\\'' let f='\\\\' let g='\\x7f' "
                 "cast(u64,a)*1000+cast(u64,b)*100+cast(u64,c)+cast(u64,d)+"
                 "cast(u64,e)+cast(u64,f)+cast(u64,g)}") ==
          13 * 1000 + 10 * 100 + 9 + 0 + 39 + 92 + 127);
  /* Contextual inference: char literal adapts to u64 and u8 seamlessly. */
  REQUIRE(run_ok("fn main(){let x='z' if x=='z' {return 1} 0}") == 1);
  REQUIRE(run_ok("fn main(){let b=b\"hi\" if b[0]=='h' && b[1]=='i' {return 42} 0}") == 42);
  reject_compile("fn main(){''}", 239);
  reject_compile("fn main(){'ab'}", 239);
  reject_compile("fn main(){'\\q'}", 239);
  reject_compile("fn main(){'a}", 239);
  reject_compile("fn main(){'a\n'}", 239);
}
static void test_text_extensions(void) {
  REQUIRE(run_ok(
      "import std::text fn main(){"
      "if !text::equals_ascii_ci(b\"Content-Type\",b\"content-type\"){return 1} "
      "if text::equals_ascii_ci(b\"abc\",b\"abcd\"){return 2} "
      "let f1=text::find_byte(b\"a@b.c\",'@',0) "
      "if !f1.ok || f1.index!=1 {return 3} "
      "let f2=text::find_bytes(b\"hello world\",b\"world\",0) "
      "if !f2.ok || f2.index!=6 {return 4} "
      "if !text::contains(b\"foobar\",b\"oba\"){return 5} "
      "let tr=text::trim_ascii(b\" \\t hi \\r\\n\") "
      "if tr.start!=3 || tr.end!=5 {return 6} "
      "let sp=text::split_once(b\"k=v\",'=') "
      "if !sp.ok || sp.index!=1 {return 7} "
      "let u=text::parse_u16(b\"65535\") "
      "if u.status!=text::Status::Ok || u.value!=65535 {return 8} "
      "let uo=text::parse_u16(b\"65536\") "
      "if uo.status!=text::Status::Overflow {return 9} "
      "let imin=text::parse_i64(b\"-9223372036854775808\") "
      "if imin.status!=text::Status::Ok || imin.value!=-9223372036854775808i64 {return 10} "
      "let imax=text::parse_i64(b\"9223372036854775807\") "
      "if imax.status!=text::Status::Ok || imax.value!=9223372036854775807i64 {return 11} "
      "let iov=text::parse_i64(b\"9223372036854775808\") "
      "if iov.status!=text::Status::Overflow {return 12} "
      "let mut buf=array(u8,64) "
      "let mut at=text::append(buf,0,b\"n=\") "
      "at=text::append_i64(buf,at,-42i64) "
      "at=text::append_byte(buf,at,',') "
      "at=text::append_u64(buf,at,77) "
      "if !text::equals(buf[..at],b\"n=-42,77\"){return 13} "
      "0}") == 0);
}
static void test_json_codec(void) {
  REQUIRE(run_ok(
      "import std::json import std::text fn main(){"
      "let src=b\"{\\\"a\\\":1,\\\"b\\\":-5,\\\"c\\\":true,\\\"d\\\":null,\\\"s\\\":\\\"hi\\\\n\\\\u0041\\\\uD83D\\\\uDE00\\\"}\" "
      "if json::validate(src)!=json::Status::Ok {return 1} "
      "let o=json::begin_object(src,0) "
      "if o.status!=json::Status::Ok {return 2} "
      "let mut at=o.next let mut first=true let mut seen=0 "
      "while true { "
      "let f=json::next_field(src,at,first,0) first=false "
      "if f.status==json::Status::Done { if seen!=5 {return 3} "
      "let mut out=array(u8,128) let mut w=json::writer_new() "
      "w=json::begin_obj(out,w) w=json::field_string(out,w,b\"k\",b\"a\\\"b\\nc\") "
      "w=json::field_i64(out,w,b\"i\",-7i64) w=json::field_bool(out,w,b\"t\",true) "
      "w=json::field_null(out,w,b\"n\") w=json::end_obj(out,w) "
      "if !w.ok {return 4} "
      "if json::validate(out[..w.at])!=json::Status::Ok {return 5} "
      "if !text::equals(out[..w.at],b\"{\\\"k\\\":\\\"a\\\\\\\"b\\\\nc\\\",\\\"i\\\":-7,\\\"t\\\":true,\\\"n\\\":null}\"){return 6} "
      "return 0 } "
      "if f.status!=json::Status::Ok {return 7} "
      "if json::key_equals(src,f,b\"a\") { "
      "let v=json::expect_u64(src,f.val_start) if v.status!=json::Status::Ok || v.value!=1 {return 8} seen=seen+1 "
      "} else if json::key_equals(src,f,b\"b\") { "
      "let v=json::expect_i64(src,f.val_start) if v.status!=json::Status::Ok || v.value!=-5i64 {return 9} seen=seen+1 "
      "} else if json::key_equals(src,f,b\"c\") { "
      "let v=json::expect_bool(src,f.val_start) if v.status!=json::Status::Ok || !v.value {return 10} seen=seen+1 "
      "} else if json::key_equals(src,f,b\"d\") { "
      "if f.kind!=json::Kind::Null {return 11} seen=seen+1 "
      "} else if json::key_equals(src,f,b\"s\") { "
      "let mut dst=array(u8,32) let ds=json::decode_string(src,f.val_start,f.val_end,dst) "
      "if ds.status!=json::Status::Ok || ds.count!=8 {return 12} "
      "if dst[0]!='h' || dst[2]!='\\n' || dst[3]!='A' || dst[4]!=0xf0u8 {return 13} seen=seen+1 "
      "} at=f.next } 99}") == 0);
  /* Negative & boundary cases: trailing garbage, leading zero, control char,
     unpaired surrogate, depth 32 vs 33. */
  REQUIRE(run_ok(
      "import std::json fn main(){"
      "if json::validate(b\"{} x\")==json::Status::Ok {return 1} "
      "if json::validate(b\"01\")==json::Status::Ok {return 2} "
      "if json::validate(b\"\\\"a\\x01b\\\"\")==json::Status::Ok {return 3} "
      "if json::validate(b\"\\\"\\\\uD800\\\"\")==json::Status::Ok {return 4} "
      "if json::validate(b\"[1,]\")==json::Status::Ok {return 5} "
      "if json::validate(b\"{\\\"a\\\":1,}\")==json::Status::Ok {return 6} "
      "if json::validate(b\"[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]\")!=json::Status::Ok {return 7} "
      "if json::validate(b\"[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]\")!=json::Status::Depth {return 8} "
      "let mut tiny=array(u8,4) let mut w=json::writer_new() "
      "w=json::write_string(tiny,w,b\"abcdef\") "
      "if w.ok {return 9} "
      "0}") == 0);
}
static void test_http_incremental_and_chunked(void) {
  /* Incremental parse_step fed 1 byte at a time must match http::parse and
     never move cursor backwards. */
  REQUIRE(run_ok(
      "import std::http import std::text fn main(){"
      "let raw=b\"POST /users/42?role=admin HTTP/1.1\\r\\nHost: localhost\\r\\nContent-Type: application/json\\r\\nContent-Length: 2\\r\\n\\r\\n{}\" "
      "let full=http::parse(raw) "
      "if full.status!=http::Status::Ok {return 1} "
      "let mut p=http::parser_new() let mut i=1 let mut last=0 "
      "while i<=len(raw) && p.status==http::Status::Partial { "
      "p=http::parse_step(p,raw[..i]) "
      "if cast(u64,p.cursor)<last {return 2} "
      "last=cast(u64,p.cursor) i=i+1 } "
      "let inc=http::parsed_request(p) "
      "if inc.status!=http::Status::Ok || inc.method!=full.method || "
      "inc.target!=full.target || inc.target_end!=full.target_end || "
      "inc.head!=full.head || inc.body!=full.body || "
      "(inc.close&&!full.close) || (!inc.close&&full.close) {return 3} "
      "let pa=http::path_of(inc,raw) let q=http::query_of(inc,raw) "
      "if !http::route_match(raw[pa.start..pa.end],b\"/users/:id\"){return 4} "
      "let id=http::route_param(raw[pa.start..pa.end],b\"/users/:id\",0) "
      "if !id.ok || !text::equals(raw[pa.start+id.start..pa.start+id.end],b\"42\"){return 5} "
      "let rv=http::query_param(raw,q,b\"role\") "
      "if !rv.ok || !text::equals(raw[rv.start..rv.end],b\"admin\"){return 6} "
      "let ct=http::find_header(raw,inc.head,b\"content-type\") "
      "if !ct.ok || !text::equals(raw[ct.start..ct.end],b\"application/json\"){return 7} "
      "0}") == 0);
  /* Chunked transfer-encoding decoder fed 1 byte at a time + streaming writer. */
  REQUIRE(run_ok(
      "import std::http import std::text fn main(){"
      "let mut buf=array(u8,128) "
      "let h=http::write_chunked_head(buf,200,b\"Content-Type: text/plain\\r\\n\",false) "
      "if h.status!=http::Status::Ok {return 1} "
      "let mut wire=array(u8,64) "
      "let c1=http::write_chunk(wire,b\"hello \") "
      "let c2=http::write_chunk(wire[c1.count..],b\"world\") "
      "let c3=http::write_chunk_end(wire[c1.count+c2.count..]) "
      "let total=c1.count+c2.count+c3.count "
      "let mut dec=http::chunk_new(64) let mut out=array(u8,32) let mut on=0 let mut i=1 "
      "while i<=total && dec.status!=http::ChunkStatus::Done { "
      "dec=http::chunk_next(dec,wire[..i]) "
      "if dec.status==http::ChunkStatus::Data { "
      "let ok=text::put(out,on,wire[dec.data_start..dec.data_end]) "
      "if !ok {return 2} on=on+(dec.data_end-dec.data_start) } "
      "if dec.status==http::ChunkStatus::Invalid || dec.status==http::ChunkStatus::Large {return 3} "
      "i=i+1 } "
      "if dec.status!=http::ChunkStatus::Done || !text::equals(out[..on],b\"hello world\"){return 4} "
      "0}") == 0);
  /* Streaming head parser accepts Transfer-Encoding: chunked while strict
     parse_step still returns Coding (501). */
  REQUIRE(run_ok(
      "import std::http fn main(){"
      "let raw=b\"POST /up HTTP/1.1\\r\\nHost: a\\r\\nTransfer-Encoding: chunked\\r\\n\\r\\n\" "
      "let p1=http::parse_step(http::parser_new(),raw) "
      "if p1.status!=http::Status::Coding {return 1} "
      "let p2=http::parse_stream_step(http::parser_new(),raw) "
      "if p2.status!=http::Status::Ok || !p2.chunked {return 2} "
      "0}") == 0);
}
static void test_web_and_netx_contracts(void) {
  REQUIRE(run_ok(
      "import std::http import std::web import std::text fn main(){"
      "let raw=b\"GET /users/7?x=1 HTTP/1.1\\r\\nHost: a\\r\\nContent-Type: application/json; charset=utf-8\\r\\n\\r\\n\" "
      "let req=http::parse(raw) let ctx=web::context(req,raw,99) "
      "if !web::is_route(ctx,raw,http::Method::Get,b\"/users/:id\"){return 1} "
      "let id=web::param(ctx,raw,b\"/users/:id\",0) "
      "if !id.ok || !text::equals(raw[id.start..id.end],b\"7\"){return 2} "
      "if !web::is_json_content(ctx,raw){return 3} "
      "let mut out=array(u8,256) "
      "let r=web::send_error(out,ctx,422,b\"bad\") "
      "if r.status!=http::Status::Ok {return 4} "
      "if !text::contains(out[..r.count],b\"X-Request-Id: 99\"){return 5} "
      "if !text::contains(out[..r.count],b\"{\\\"error\\\":\\\"bad\\\",\\\"status\\\":422}\"){return 6} "
      "0}") == 0);
  /* std::netx requires net permission (E017); supported natively on macOS and
     on Linux x86-64, where it needs a linker (E504 without one), and refused for
     a target that is unknown (E503). */
  Error e;
  Program *p = build("import std::netx fn main(){netx::capacity()}", &e);
  REQUIRE(p && uses_network(p) && uses_netx(p));
  uint64_t v = 0;
  REQUIRE(!evaluate(p, &v, &e) && e.code == 17);
  Object o = {0};
  REQUIRE(emit_native(p, find_target("x86_64-macos"), &o, &e) && o.bytes &&
          o.size > 0);
  free_object(&o);
  REQUIRE(emit_native(p, find_target("x86_64-linux"), &o, &e) && o.bytes &&
          o.size > 0);
  free_object(&o);
  Object alone = {0};
  REQUIRE(!emit_program(p, find_target("x86_64-linux"), MODE_APPLICATION, &o,
                        &alone, &e) &&
          e.code == 504 && !o.bytes && !alone.bytes);
  REQUIRE(emit_native(p, find_target("aarch64-macos"), &o, &e) && o.bytes &&
          o.size > 0);
  free_object(&o);
  REQUIRE(!emit_native(p, find_target("aarch64-linux"), &o, &e) && e.code == 503);
  release(p);
  /* Every target lowers all 9 EryIR 13 NETX operations and passes the
     independent witness. */
  p = build(
      "import std::netx fn main(){"
      "let mut buf=array(u8,64) let mut out=array(u8,64) let mut ev=array(u8,64) "
      "let c0=netx::capacity() let c1=netx::live_count() "
      "let r0=netx::resolve(b\"127.0.0.1\",out) "
      "let l0=netx::listen(b\"127.0.0.1\",0u16,netx::flag_ipv4()) "
      "let h=l0.count "
      "let p0=netx::port(h) "
      "let cn=netx::connect_until(b\"127.0.0.1\",cast(u16,p0.count),netx::flag_ipv4(),netx::deadline(100)) "
      "let a0=netx::accept(h,0) "
      "let hw=netx::set_high_water(a0.count,4096) "
      "let s0=netx::send(a0.count,b\"x\") "
      "let rv=netx::recv(cn.count,buf) "
      "let wt=netx::wait(netx::deadline(1),ev) "
      "let tc=netx::tls_reset_ca() "
      "let ig1=netx::close(cn.count) let ig2=netx::close(a0.count) let ig3=netx::close(h) "
      "c0+c1+r0.count+p0.count+hw.count+s0.count+rv.count+wt.count+tc.count}",
      &e);
  REQUIRE(p && uses_netx(p));
  static const char *const targets[] = {"x86_64-linux", "x86_64-macos",
                                        "aarch64-macos"};
  for (unsigned k = 0; k < 3; k++) {
    REQUIRE(emit_native_mode(p, find_target(targets[k]), MODE_APPLICATION, &o,
                             &e) &&
            o.bytes && o.size > 0);
    free_object(&o);
  }
  release(p);
}
int main(void) {
  test_char_literals();
  test_text_extensions();
  test_json_codec();
  test_http_incremental_and_chunked();
  test_web_and_netx_contracts();
  puts("backend_core: char literals, text, json, http incremental/chunked, "
       "web, netx contracts OK");
  return 0;
}
