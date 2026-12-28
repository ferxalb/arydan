/* Serialization (json.encode) and method lowering for bounded JSON model
   lists (List[T], List[T, N]), including direct owner.list_field.{len,get}
   access without copying owning buffers. */
#include "frontend/parser.h"

static bool match_ident_after(const Parser *p, unsigned from, const char *want,
                              unsigned *after_out) {
  unsigned a = from;
  while (a < p->length && (p->src[a] == ' ' || p->src[a] == '\t'))
    a++;
  unsigned b = a;
  while (b < p->length &&
         ((p->src[b] >= 'a' && p->src[b] <= 'z') ||
          (p->src[b] >= 'A' && p->src[b] <= 'Z') ||
          (p->src[b] >= '0' && p->src[b] <= '9') || p->src[b] == '_'))
    b++;
  const size_t n = strlen(want);
  if (b - a != n || memcmp(p->src + a, want, n))
    return false;
  if (after_out)
    *after_out = b;
  return true;
}

static bool extract_leaf(Parser *p, Value obj, unsigned leaf,
                         unsigned char type, Span at, Value *out) {
  Inst i = {.op = EXTRACT, .type = type, .at = at, .n = 1, .target = leaf};
  i.arg[0] = obj.reg;
  out->implied = 0;
  return emit(p, i, out);
}

static bool list_elem_at(Parser *p, unsigned char list_type, uint32_t base_reg,
                         unsigned part, Span dot, unsigned depth, Value *out) {
  if (!need(p, '('))
    return false;
  out->implied = 0;
  Value idx, data, res;
  if (!expression(p, &idx, depth + 1) || !require(p, &idx, U64, idx.at) ||
      !need(p, ')'))
    return false;
  const unsigned char inner =
      (unsigned char)p->front->type_inner[list_type - TYPE_FIRST];
  Access da = {.base = base_reg,
               .part = (uint16_t)part,
               .elem = U8,
               .root = origin_of(base_reg, part),
               .at = dot};
  if (!all_of(p, &da, dot, &data))
    return false;
  Value args[2] = {data, idx};
  if (inner == BUFFER + U8) {
    if (!library_call(p, USE_MODEL, "packed_text_at", args, 2, dot, out))
      return false;
    out->text = true;
    return true;
  }
  if (inner == BOOL)
    return library_call(p, USE_MODEL, "list_bool_at", args, 2, dot, out);
  if (is_integer(inner)) {
    const bool minus = is_signed(inner);
    if (!library_call(p, USE_MODEL, minus ? "packed_i64_at" : "packed_u64_at",
                      args, 2, dot, &res))
      return false;
    if (inner != (minus ? I64 : U64)) {
      Value nv;
      if (!convert(p, inner, dot, &res, &nv))
        return false;
      res = nv;
    }
    *out = res;
    return true;
  }
  if (is_struct(p->ir, inner)) {
    Value zero = {.type = U64, .at = dot}, len_v, span_i, ist, ien, ok_unused;
    Inst li = {.op = LEN, .type = U64, .at = dot, .n = 1};
    li.arg[0] = data.reg;
    Inst fi0 = {.op = FIELD, .type = U64, .at = dot, .n = 1, .target = 0};
    Inst fi1 = {.op = FIELD, .type = U64, .at = dot, .n = 1, .target = 1};
    if (!push(p, (Inst){.op = CONSTANT, .type = U64, .at = dot, .value = 0},
              &zero.reg) ||
        !emit(p, li, &len_v))
      return false;
    Value ia[4] = {data, zero, len_v, idx};
    if (!library_call(p, USE_MODEL, "list_item", ia, 4, dot, &span_i))
      return false;
    fi0.arg[0] = span_i.reg;
    fi1.arg[0] = span_i.reg;
    return emit(p, fi0, &ist) && emit(p, fi1, &ien) &&
           model_decode_object(p, inner, data, ist, ien, 1, dot, dot, out,
                               &ok_unused);
  }
  return fail(p, 219, dot, "unsupported list element access");
}

bool list_method(Parser *p, Value *out, unsigned depth, bool *handled) {
  *handled = false;
  const unsigned t = decided(&p->types, out->type);
  if (!t || !is_struct(p->ir, t) || p->front->type_meta[t - TYPE_FIRST] != 2)
    return true;
  const Span dot = p->tok;
  const bool is_len = match_ident_after(p, dot.end, "len", NULL);
  const bool is_get = match_ident_after(p, dot.end, "get", NULL);
  if (!is_len && !is_get)
    return true;
  *handled = true;
  advance(p);
  advance(p);
  if (is_len) {
    if (take(p, '(') && !need(p, ')'))
      return false;
    return extract_leaf(p, *out, 0, U64, dot, out);
  }
  return list_elem_at(p, (unsigned char)t, out->reg, 0, dot, depth, out);
}

bool list_at_place(Parser *p, uint32_t base_reg, unsigned char list_type,
                   unsigned leaf, unsigned part, Span dot, unsigned depth,
                   bool *handled, Value *out) {
  *handled = false;
  if (p->kind != '.')
    return true;
  const bool is_len = match_ident_after(p, p->tok.end, "len", NULL);
  const bool is_get = match_ident_after(p, p->tok.end, "get", NULL);
  if (!is_len && !is_get)
    return true;
  *handled = true;
  advance(p);
  advance(p);
  if (is_len) {
    if (take(p, '(') && !need(p, ')'))
      return false;
    Value obj = {.reg = base_reg, .at = dot};
    return extract_leaf(p, obj, leaf, U64, dot, out);
  }
  return list_elem_at(p, list_type, base_reg, part, dot, depth, out);
}

bool list_field_method(Parser *p, Value *out, unsigned depth, bool *handled) {
  *handled = false;
  const unsigned t = decided(&p->types, out->type);
  if (!t || !is_struct(p->ir, t))
    return true;
  const Span dot1 = p->tok;
  unsigned a = dot1.end;
  while (a < p->length && (p->src[a] == ' ' || p->src[a] == '\t'))
    a++;
  unsigned b = a;
  while (b < p->length &&
         ((p->src[b] >= 'a' && p->src[b] <= 'z') ||
          (p->src[b] >= 'A' && p->src[b] <= 'Z') ||
          (p->src[b] >= '0' && p->src[b] <= '9') || p->src[b] == '_'))
    b++;
  if (b == a)
    return true;
  const Type d = p->ir->types[t - TYPE_FIRST];
  Frontend *f = p->front;
  unsigned leaf = 0, part = 0, ft = 0;
  bool found = false;
  for (unsigned k = 0; k < d.count; k++) {
    const unsigned fidx = d.first + k;
    const Name *nm = &f->names.name[p->ir->field_name[fidx]];
    const unsigned char cur_t = p->ir->field_type[fidx];
    if (nm->length == b - a && !memcmp(nm->text, p->src + a, nm->length)) {
      ft = cur_t;
      found = true;
      break;
    }
    const Shape sh = shape_of(p->ir, &p->layout, cur_t);
    leaf += sh.leaves;
    part += sh.buffers;
  }
  if (!found || !is_struct(p->ir, ft) || f->type_meta[ft - TYPE_FIRST] != 2)
    return true;
  unsigned c = b;
  while (c < p->length && (p->src[c] == ' ' || p->src[c] == '\t'))
    c++;
  if (c >= p->length || p->src[c] != '.')
    return true;
  const bool is_len = match_ident_after(p, c + 1, "len", NULL);
  const bool is_get = match_ident_after(p, c + 1, "get", NULL);
  if (!is_len && !is_get)
    return true;
  *handled = true;
  advance(p);
  advance(p);
  advance(p);
  advance(p);
  if (is_len) {
    if (take(p, '(') && !need(p, ')'))
      return false;
    return extract_leaf(p, *out, leaf, U64, dot1, out);
  }
  return list_elem_at(p, (unsigned char)ft, out->reg, part, dot1, depth, out);
}

static bool encode_field(Parser *p, uint32_t buf_reg, uint32_t w_slot,
                         unsigned w_type, unsigned char ft, uint8_t fkind,
                         unsigned fidx, unsigned base_reg, unsigned leaf,
                         unsigned part, bool top_level, Span at);

static bool encode_struct_fields(Parser *p, uint32_t buf_reg, uint32_t w_slot,
                                 unsigned w_type, unsigned char t,
                                 unsigned base_reg, unsigned leaf0,
                                 unsigned part0, bool top_level, Span at) {
  const Type d = p->ir->types[t - TYPE_FIRST];
  Frontend *f = p->front;
  unsigned ok_sym;
  if (!known_name(p, "ok", &ok_sym))
    return false;
  unsigned leaf = leaf0, part = part0;
  for (unsigned k = 0; k < d.count; k++) {
    const unsigned fidx = d.first + k;
    const unsigned char ft = p->ir->field_type[fidx];
    const uint8_t fkind = f->field_kind[fidx];
    const Shape sh = shape_of(p->ir, &p->layout, ft);
    if (!(top_level && ft == BOOL && p->ir->field_name[fidx] == ok_sym)) {
      if (!encode_field(p, buf_reg, w_slot, w_type, ft, fkind, fidx, base_reg,
                        leaf, part, false, at))
        return false;
    }
    leaf += sh.leaves;
    part += sh.buffers;
  }
  return true;
}

static bool encode_field(Parser *p, uint32_t buf_reg, uint32_t w_slot,
                         unsigned w_type, unsigned char ft, uint8_t fkind,
                         unsigned fidx, unsigned base_reg, unsigned leaf,
                         unsigned part, bool top_level, Span at) {
  Frontend *f = p->front;
  (void)top_level;
  Value key, w_cur, w_next, buf_s;
  if (!model_field_key(p, fidx, at, &key) ||
      !load_slot(p, w_slot, (uint16_t)w_type, at, &w_cur))
    return false;
  if (fkind == 3) {
    /* Opt<T>: skip when missing, emit null when is_null, else emit value. */
    const unsigned char inner = (unsigned char)f->field_inner[fidx];
    Value is_null, is_miss, obj = {.reg = base_reg, .at = at};
    if (!extract_leaf(p, obj, leaf + 1, BOOL, at, &is_null) ||
        !extract_leaf(p, obj, leaf + 2, BOOL, at, &is_miss))
      return false;
    const unsigned bm = p->block;
    close_block(p, BRANCH, is_miss.reg, at);
    if (!open_block(p, at))
      return false;
    p->ir->blocks[bm].other = p->block;
    const unsigned bn = p->block;
    close_block(p, BRANCH, is_null.reg, at);
    if (!open_block(p, at))
      return false;
    p->ir->blocks[bn].to = p->block;
    if (!model_fresh_buf(p, buf_reg, true, at, &buf_s))
      return false;
    Value na[3] = {buf_s, w_cur, key};
    if (!model_json_call(p, "field_null", na, 3, at, &w_next) ||
        !store(p, w_slot, w_next.reg, at))
      return false;
    const unsigned jn = p->block;
    close_block(p, JUMP, 0, at);
    if (!open_block(p, at))
      return false;
    p->ir->blocks[bn].other = p->block;
    if (!encode_field(p, buf_reg, w_slot, w_type, inner,
                      inner == BUFFER + U8 ? 1 : 0, fidx, base_reg, leaf + 3,
                      part, false, at))
      return false;
    const unsigned jv = p->block;
    close_block(p, JUMP, 0, at);
    if (!open_block(p, at))
      return false;
    p->ir->blocks[bm].to = p->ir->blocks[jn].to = p->ir->blocks[jv].to =
        p->block;
    return true;
  }
  if (ft == BUFFER + U8) {
    Access ba = {.base = base_reg,
                 .part = (uint16_t)part,
                 .elem = U8,
                 .root = origin_of(base_reg, part),
                 .at = at};
    Value sv;
    if (!all_of(p, &ba, at, &sv) ||
        !model_fresh_buf(p, buf_reg, true, at, &buf_s))
      return false;
    Value args[4] = {buf_s, w_cur, key, sv};
    return model_json_call(p, "field_string", args, 4, at, &w_next) &&
           store(p, w_slot, w_next.reg, at);
  }
  if (ft == BOOL) {
    Value obj = {.reg = base_reg, .at = at}, bv;
    if (!extract_leaf(p, obj, leaf, BOOL, at, &bv) ||
        !model_fresh_buf(p, buf_reg, true, at, &buf_s))
      return false;
    Value args[4] = {buf_s, w_cur, key, bv};
    return model_json_call(p, "field_bool", args, 4, at, &w_next) &&
           store(p, w_slot, w_next.reg, at);
  }
  if (is_integer(ft)) {
    const bool minus = is_signed(ft);
    Value obj = {.reg = base_reg, .at = at}, iv, wide;
    if (!extract_leaf(p, obj, leaf, ft, at, &iv))
      return false;
    if (ft != (minus ? I64 : U64)) {
      if (!convert(p, minus ? I64 : U64, at, &iv, &wide))
        return false;
      iv = wide;
    }
    if (!model_fresh_buf(p, buf_reg, true, at, &buf_s))
      return false;
    Value args[4] = {buf_s, w_cur, key, iv};
    return model_json_call(p, minus ? "field_i64" : "field_u64", args, 4, at,
                           &w_next) &&
           store(p, w_slot, w_next.reg, at);
  }
  if (is_struct(p->ir, ft) && f->type_meta[ft - TYPE_FIRST] == 2) {
    const unsigned char inner = (unsigned char)f->type_inner[ft - TYPE_FIRST];
    Access ba = {.base = base_reg,
                 .part = (uint16_t)part,
                 .elem = U8,
                 .root = origin_of(base_reg, part),
                 .at = at};
    Value dv;
    if (!all_of(p, &ba, at, &dv) ||
        !model_fresh_buf(p, buf_reg, true, at, &buf_s))
      return false;
    if (is_struct(p->ir, inner)) {
      Value args[4] = {buf_s, w_cur, key, dv};
      return library_call(p, USE_MODEL, "append_raw_field", args, 4, at,
                          &w_next) &&
             store(p, w_slot, w_next.reg, at);
    }
    Value ka[3] = {buf_s, w_cur, key};
    if (!model_json_call(p, "write_key", ka, 3, at, &w_next) ||
        !model_fresh_buf(p, buf_reg, true, at, &buf_s))
      return false;
    const char *fn = inner == BUFFER + U8 ? "encode_texts"
                     : inner == BOOL      ? "encode_bools"
                     : is_signed(inner)   ? "encode_i64s"
                                          : "encode_u64s";
    Value ea[3] = {buf_s, w_next, dv};
    return library_call(p, USE_MODEL, fn, ea, 3, at, &w_next) &&
           store(p, w_slot, w_next.reg, at);
  }
  if (is_struct(p->ir, ft) && f->type_meta[ft - TYPE_FIRST] == 0) {
    Value w1, w2, w3;
    if (!model_fresh_buf(p, buf_reg, true, at, &buf_s))
      return false;
    Value ka[3] = {buf_s, w_cur, key};
    if (!model_json_call(p, "write_key", ka, 3, at, &w1) ||
        !model_fresh_buf(p, buf_reg, true, at, &buf_s))
      return false;
    Value oa[2] = {buf_s, w1};
    if (!model_json_call(p, "begin_obj", oa, 2, at, &w2) ||
        !store(p, w_slot, w2.reg, at) ||
        !encode_struct_fields(p, buf_reg, w_slot, w_type, ft, base_reg, leaf,
                              part, false, at) ||
        !load_slot(p, w_slot, (uint16_t)w_type, at, &w3) ||
        !model_fresh_buf(p, buf_reg, true, at, &buf_s))
      return false;
    Value ea[2] = {buf_s, w3};
    return model_json_call(p, "end_obj", ea, 2, at, &w_next) &&
           store(p, w_slot, w_next.reg, at);
  }
  return fail(p, 246, at, "unsupported field type in json.encode");
}

bool encoded(Parser *p, Span at, Value *val, Value *out) {
  const unsigned t = decided(&p->types, val->type);
  if (!t || !is_struct(p->ir, t))
    return fail(p, 246, at, "json.encode takes a struct");
  const unsigned temps = p->ntemps;
  Value buf, buf_mut, buf_ro, w0, w1, w2, w3;
  if (!library_call(p, USE_MODEL, "writer_room", NULL, 0, at, &buf))
    return false;
  p->temp[p->ntemps++] = buf.reg;
  if (!model_fresh_buf(p, buf.reg, true, at, &buf_mut) ||
      !model_json_call(p, "writer_new", NULL, 0, at, &w0))
    return false;
  Value ba[2] = {buf_mut, w0};
  if (!model_json_call(p, "begin_obj", ba, 2, at, &w1))
    return false;
  uint32_t w_slot;
  if (!new_slot(p, (unsigned char)w0.type, at, &w_slot) ||
      !store(p, w_slot, w1.reg, at) ||
      !encode_struct_fields(p, buf.reg, w_slot, w0.type, (unsigned char)t,
                            val->reg, 0, 0, true, at) ||
      !load_slot(p, w_slot, w0.type, at, &w2) ||
      !model_fresh_buf(p, buf.reg, true, at, &buf_mut))
    return false;
  Value ea[2] = {buf_mut, w2};
  if (!model_json_call(p, "end_obj", ea, 2, at, &w3) ||
      !model_fresh_buf(p, buf.reg, false, at, &buf_ro))
    return false;
  Value fa[2] = {buf_ro, w3};
  if (!library_call(p, USE_MODEL, "writer_finish", fa, 2, at, out))
    return false;
  out->text = true;
  return drop_temps(p, temps, at);
}
