/* Compile-time typed JSON model generation for the 2026 edition:
   - nested typed objects
   - bounded typed collections (List[T], List[T, N])
   - optional/nullable fields (T?) with explicit missing vs null vs present
   - strict UTF-8, escape decoding and duplicate-key rejection (via std::model)
   - field & array-index diagnostics (json.diagnose / req.json_diagnose)
   - deterministic round-trip encoding (json.encode)
   Zero reflection, zero garbage collection and zero EryIR changes. */
#include "frontend/parser.h"

static uint64_t top_of(unsigned t) {
  return is_signed(t) ? type_sign(t) - 1 : type_mask(t);
}

static bool kconst(Parser *p, unsigned char t, uint64_t v, Span at,
                   Value *out) {
  *out = (Value){.type = t, .at = at};
  return push(p, (Inst){.op = CONSTANT, .type = t, .at = at, .value = v},
              &out->reg);
}

/* Logical AND for BOOL values (EryIR BAND accepts integers only). */
static bool bool_and(Parser *p, Span at, Value a, Value b, Value *out) {
  uint32_t s;
  Value fb;
  if (!kconst(p, BOOL, 0, at, &fb) || !new_slot(p, BOOL, at, &s) ||
      !store(p, s, fb.reg, at))
    return false;
  const unsigned br = p->block;
  close_block(p, BRANCH, a.reg, at);
  if (!open_block(p, at))
    return false;
  p->ir->blocks[br].to = p->block;
  if (!store(p, s, b.reg, at))
    return false;
  const unsigned j = p->block;
  close_block(p, JUMP, 0, at);
  if (!open_block(p, at))
    return false;
  p->ir->blocks[br].other = p->ir->blocks[j].to = p->block;
  return load_slot(p, s, BOOL, at, out);
}

static bool field_of(Parser *p, Value obj, unsigned target, unsigned char type,
                     Span at, Value *out) {
  Inst i = {.op = FIELD, .type = type, .at = at, .n = 1, .target = target};
  i.arg[0] = obj.reg;
  return emit(p, i, out);
}

bool model_field_key(Parser *p, unsigned fidx, Span at, Value *out) {
  const Name *nm = &p->front->names.name[p->ir->field_name[fidx]];
  Access a = {.elem = U8, .at = at};
  if (!named_array(p, nm->text, nm->length, at, &a.base))
    return false;
  a.root = a.base;
  return all_of(p, &a, at, out);
}

static bool field_key(Parser *p, unsigned fidx, Span at, Value *out) {
  return model_field_key(p, fidx, at, out);
}

bool model_json_call(Parser *p, const char *name_, Value *args, unsigned n,
                     Span at, Value *out) {
  const Frontend *f = p->front;
  unsigned mid = MODULES, gid;
  for (unsigned m = 0; m < module_count(p->ir); m++) {
    const char *of = f->source[f->scope[m].source].name;
    if (of && !strcmp(of, "std::json")) {
      mid = m;
      break;
    }
  }
  if (mid >= MODULES || !known_name(p, name_, &gid))
    return fail(p, 205, at, "expected std::json");
  const Scope *s = &f->scope[mid];
  const Item *item = find_item(s, s->count, gid, 1u << ITEM_FUNCTION);
  if (!item)
    return fail(p, 205, at, "expected std::json function");
  Inst i = {.op = CALL, .at = at, .n = (unsigned char)n};
  for (unsigned x = 0; x < n; x++)
    i.arg[x] = args[x].reg;
  out->at = at;
  return finish_call(p, item, mid, &i, args, p->nheld, out);
}

static bool decode_object(Parser *p, unsigned char t, Value bytes, Value from,
                          Value to, unsigned depth, bool top_level, Span where,
                          Span at, Value *out, Value *ok_out);

static bool decode_value(Parser *p, unsigned char t, bool is_text,
                         unsigned bound, Value bytes, Value start, Value end,
                         Value kind, unsigned depth, Span where, Span at,
                         Value *out, Value *ok_out) {
  Frontend *f = p->front;
  if (depth > TYPE_NEST)
    return fail(p, 246, where, "JSON model nesting limit exceeded");
  if (t == BUFFER + U8 && is_text) {
    Value args[4] = {bytes, start, end, kind};
    Value ok_u64, one;
    return library_call(p, USE_MODEL, "text_at", args, 4, at, out) &&
           library_call(p, USE_MODEL, "has_text_at", args, 4, at, &ok_u64) &&
           kconst(p, U64, 1, at, &one) && combine(p, EQ, at, &ok_u64, &one) &&
           ((*ok_out = ok_u64), true);
  }
  if (t == BOOL) {
    Value args[4] = {bytes, start, end, kind};
    Value res, val, found, one;
    return library_call(p, USE_MODEL, "truth_at", args, 4, at, &res) &&
           field_of(p, res, 0, BOOL, at, &val) &&
           field_of(p, res, 1, U64, at, &found) &&
           kconst(p, U64, 1, at, &one) && combine(p, EQ, at, &found, &one) &&
           ((*out = val), (*ok_out = found), true);
  }
  if (is_integer(t)) {
    const bool minus = is_signed(t);
    Value args[6] = {bytes, start, end, kind};
    if (!kconst(p, minus ? I64 : U64, top_of(t), at, &args[4]))
      return false;
    if (minus && !kconst(p, I64, ~top_of(t), at, &args[5]))
      return false;
    Value res, val, narrow, found, one;
    if (!library_call(p, USE_MODEL, minus ? "signed_at" : "number_at", args,
                      minus ? 6 : 5, at, &res) ||
        !field_of(p, res, 0, minus ? I64 : U64, at, &val) ||
        !field_of(p, res, 1, U64, at, &found) ||
        !kconst(p, U64, 1, at, &one) || !combine(p, EQ, at, &found, &one))
      return false;
    if (t != (minus ? I64 : U64)) {
      if (!convert(p, t, at, &val, &narrow))
        return false;
      val = narrow;
    }
    *out = val;
    *ok_out = found;
    return true;
  }
  if (is_struct(p->ir, t) && f->type_meta[t - TYPE_FIRST] == 2) {
    const unsigned char inner = (unsigned char)f->type_inner[t - TYPE_FIRST];
    const unsigned lim = bound ? bound : f->type_bound[t - TYPE_FIRST];
    Value lim_v, depth_v, packed, cnt, data, none_v, is_ok, kind_ok, four;
    if (!kconst(p, U64, lim, at, &lim_v) ||
        !kconst(p, U64, depth + 1, at, &depth_v) ||
        !kconst(p, U64, 4, at, &four) ||
        !kconst(p, U64, 0xffffffffu, at, &none_v))
      return false;
    kind_ok = kind;
    if (!combine(p, EQ, at, &kind_ok, &four))
      return false;
    if (inner == BUFFER + U8) {
      Value args[5] = {bytes, start, end, lim_v, depth_v};
      if (!library_call(p, USE_MODEL, "pack_texts", args, 5, at, &packed))
        return false;
    } else if (inner == BOOL) {
      Value args[5] = {bytes, start, end, lim_v, depth_v};
      if (!library_call(p, USE_MODEL, "pack_bools", args, 5, at, &packed))
        return false;
    } else if (is_integer(inner) && !is_signed(inner)) {
      Value hi;
      if (!kconst(p, U64, top_of(inner), at, &hi))
        return false;
      Value args[6] = {bytes, start, end, lim_v, hi, depth_v};
      if (!library_call(p, USE_MODEL, "pack_u64s", args, 6, at, &packed))
        return false;
    } else if (is_integer(inner) && is_signed(inner)) {
      Value hi, lo;
      if (!kconst(p, I64, top_of(inner), at, &hi) ||
          !kconst(p, I64, ~top_of(inner), at, &lo))
        return false;
      Value args[7] = {bytes, start, end, lim_v, hi, lo, depth_v};
      if (!library_call(p, USE_MODEL, "pack_i64s", args, 7, at, &packed))
        return false;
    } else if (is_struct(p->ir, inner)) {
      Value args[5] = {bytes, start, end, lim_v, depth_v};
      if (!library_call(p, USE_MODEL, "list_count", args, 5, at, &cnt))
        return false;
      Access sl = {.base = bytes.reg,
                   .index = start.reg,
                   .high = end.reg,
                   .slice = true,
                   .elem = U8,
                   .root = bytes.root,
                   .at = at};
      Value sub, good_cnt, zero, one, idx_v, ok_slot_v;
      uint32_t idx_slot, ok_slot;
      if (!new_slot(p, U64, at, &idx_slot) ||
          !new_slot(p, BOOL, at, &ok_slot) || !kconst(p, U64, 0, at, &zero) ||
          !kconst(p, U64, 1, at, &one) || !store(p, idx_slot, zero.reg, at))
        return false;
      good_cnt = cnt;
      if (!combine(p, NE, at, &good_cnt, &none_v) ||
          !store(p, ok_slot, good_cnt.reg, at))
        return false;
      const unsigned loop_in = p->block;
      close_block(p, JUMP, 0, at);
      if (!open_block(p, at))
        return false;
      const unsigned hdr = p->ir->blocks[loop_in].to = p->block;
      if (!load_slot(p, idx_slot, U64, at, &idx_v) ||
          !load_slot(p, ok_slot, BOOL, at, &ok_slot_v) ||
          !combine(p, LT, at, &idx_v, &cnt))
        return false;
      Value go;
      if (!bool_and(p, at, ok_slot_v, idx_v, &go))
        return false;
      const unsigned br = p->block;
      close_block(p, BRANCH, go.reg, at);
      if (!open_block(p, at))
        return false;
      p->ir->blocks[br].to = p->block;
      Value iargs[4] = {bytes, start, end};
      if (!load_slot(p, idx_slot, U64, at, &iargs[3]))
        return false;
      Value span_i, ist, ien, unused_s, elem_ok;
      if (!library_call(p, USE_MODEL, "list_item", iargs, 4, at, &span_i) ||
          !field_of(p, span_i, 0, U64, at, &ist) ||
          !field_of(p, span_i, 1, U64, at, &ien) ||
          !decode_object(p, inner, bytes, ist, ien, depth + 1, false, where, at,
                         &unused_s, &elem_ok))
        return false;
      if (p->layout.type[inner - TYPE_FIRST].buffers != 0) {
        p->temp[p->ntemps++] = unused_s.reg;
        if (!drop_temps(p, p->ntemps - 1, at))
          return false;
      }
      if (!store(p, ok_slot, elem_ok.reg, at))
        return false;
      Value cur_i;
      if (!load_slot(p, idx_slot, U64, at, &cur_i) ||
          !combine(p, ADD, at, &cur_i, &one) ||
          !store(p, idx_slot, cur_i.reg, at))
        return false;
      const unsigned back = p->block;
      close_block(p, JUMP, 0, at);
      if (!open_block(p, at))
        return false;
      p->ir->blocks[back].to = hdr;
      p->ir->blocks[br].other = p->block;
      if (!load_slot(p, ok_slot, BOOL, at, &is_ok) ||
          !element(p, &sl, at, &sub) ||
          !library_call(p, USE_CORE, "copied", &sub, 1, at, &data))
        return false;
      uint32_t vals[2] = {cnt.reg, data.reg};
      if (!bool_and(p, at, is_ok, kind_ok, ok_out))
        return false;
      return make_struct(p, t, at, vals, out);
    } else
      return fail(p, 246, where, "unsupported list element type in model");
    Value packed_ro;
    Access pra = {.base = packed.reg,
                  .elem = U8,
                  .root = packed.reg,
                  .at = at};
    if (!all_of(p, &pra, at, &packed_ro) ||
        !library_call(p, USE_MODEL, "packed_count", &packed_ro, 1, at, &cnt))
      return false;
    is_ok = cnt;
    if (!combine(p, NE, at, &is_ok, &none_v) ||
        !bool_and(p, at, is_ok, kind_ok, ok_out))
      return false;
    uint32_t vals[2] = {cnt.reg, packed.reg};
    return make_struct(p, t, at, vals, out);
  }
  if (is_struct(p->ir, t) && f->type_meta[t - TYPE_FIRST] == 0)
    return decode_object(p, t, bytes, start, end, depth + 1, false, where, at,
                         out, ok_out);
  return fail(p, 246, where, "unsupported field type in JSON model");
}

static bool decode_object(Parser *p, unsigned char t, Value bytes, Value from,
                          Value to, unsigned depth, bool top_level, Span where,
                          Span at, Value *out, Value *ok_out) {
  if (!is_struct(p->ir, t))
    return fail(p, 246, where, "a model is a struct with ok: Bool");
  const Type d = p->ir->types[t - TYPE_FIRST];
  Frontend *f = p->front;
  uint32_t value[MEMBERS] = {0};
  Value seen, all_ok, one, zero;
  unsigned ok_sym, verdict = MEMBERS;
  if (!known_name(p, "ok", &ok_sym) || !kconst(p, U64, 0, at, &seen) ||
      !kconst(p, U64, 1, at, &one) || !kconst(p, U64, 0, at, &zero) ||
      !kconst(p, BOOL, 1, at, &all_ok))
    return false;
  for (unsigned k = 0; k < d.count; k++) {
    const unsigned fidx = d.first + k;
    const unsigned char ft = p->ir->field_type[fidx];
    const uint8_t fkind = f->field_kind[fidx];
    if (top_level && ft == BOOL && p->ir->field_name[fidx] == ok_sym) {
      verdict = k;
      continue;
    }
    Value key, info, st, en, kd, fd;
    if (!field_key(p, fidx, at, &key))
      return false;
    Value args[4] = {bytes, from, to, key};
    if (!library_call(p, USE_MODEL, "field_info", args, 4, at, &info) ||
        !field_of(p, info, 0, U64, at, &st) ||
        !field_of(p, info, 1, U64, at, &en) ||
        !field_of(p, info, 2, U64, at, &kd) ||
        !field_of(p, info, 3, U64, at, &fd))
      return false;
    if (fkind == 3) {
      const unsigned char inner = (unsigned char)f->field_inner[fidx];
      Value is_missing = fd, is_null = fd, is_pres = fd, two, false_b;
      if (!kconst(p, U64, 2, at, &two) || !kconst(p, BOOL, 0, at, &false_b) ||
          !combine(p, EQ, at, &is_missing, &zero) ||
          !combine(p, EQ, at, &is_null, &one) ||
          !combine(p, EQ, at, &is_pres, &two))
        return false;
      Value inc_seen = seen;
      if (!combine(p, ADD, at, &inc_seen, &one))
        return false;
      uint32_t seen_slot, ok_slot, pres_slot, null_slot, miss_slot, val_slot;
      if (!new_slot(p, U64, at, &seen_slot) ||
          !new_slot(p, BOOL, at, &ok_slot) ||
          !new_slot(p, BOOL, at, &pres_slot) ||
          !new_slot(p, BOOL, at, &null_slot) ||
          !new_slot(p, BOOL, at, &miss_slot))
        return false;
      const bool own_inner =
          inner == BUFFER + U8 ||
          (is_struct(p->ir, inner) &&
           p->layout.type[inner - TYPE_FIRST].buffers != 0);
      if (!own_inner && !new_slot(p, inner, at, &val_slot))
        return false;
      Value iv, iok;
      if (!decode_value(p, inner, inner == BUFFER + U8, 0, bytes, st, en, kd,
                        depth, where, at, &iv, &iok))
        return false;
      if (!store(p, seen_slot, seen.reg, at) ||
          !store(p, ok_slot, all_ok.reg, at) ||
          !store(p, pres_slot, false_b.reg, at) ||
          !store(p, null_slot, is_null.reg, at) ||
          !store(p, miss_slot, is_missing.reg, at))
        return false;
      if (!own_inner && !store(p, val_slot, iv.reg, at))
        return false;
      const unsigned br = p->block;
      close_block(p, BRANCH, is_missing.reg, at);
      if (!open_block(p, at))
        return false;
      p->ir->blocks[br].other = p->block;
      if (!store(p, seen_slot, inc_seen.reg, at))
        return false;
      const unsigned br2 = p->block;
      close_block(p, BRANCH, is_pres.reg, at);
      if (!open_block(p, at))
        return false;
      p->ir->blocks[br2].to = p->block;
      Value nok;
      if (!bool_and(p, at, all_ok, iok, &nok) || !store(p, ok_slot, nok.reg, at) ||
          !store(p, pres_slot, iok.reg, at))
        return false;
      const unsigned j1 = p->block;
      close_block(p, JUMP, 0, at);
      if (!open_block(p, at))
        return false;
      p->ir->blocks[br].to = p->ir->blocks[br2].other =
          p->ir->blocks[j1].to = p->block;
      Value pr, nl, ms, ov;
      if (!load_slot(p, seen_slot, U64, at, &seen) ||
          !load_slot(p, ok_slot, BOOL, at, &all_ok) ||
          !load_slot(p, pres_slot, BOOL, at, &pr) ||
          !load_slot(p, null_slot, BOOL, at, &nl) ||
          !load_slot(p, miss_slot, BOOL, at, &ms))
        return false;
      if (own_inner)
        ov = iv;
      else if (!load_slot(p, val_slot, inner, at, &ov))
        return false;
      uint32_t opt_vals[4] = {pr.reg, nl.reg, ms.reg, ov.reg};
      Value opt_s;
      if (!make_struct(p, ft, at, opt_vals, &opt_s))
        return false;
      value[k] = opt_s.reg;
    } else {
      Value fv, fok, two, fpres;
      if (!decode_value(p, ft, fkind == 1, f->field_bound[fidx], bytes, st, en,
                        kd, depth, where, at, &fv, &fok) ||
          !kconst(p, U64, 2, at, &two))
        return false;
      fpres = fd;
      if (!combine(p, EQ, at, &fpres, &two) || !combine(p, ADD, at, &seen, &one))
        return false;
      Value good_f;
      if (!bool_and(p, at, fpres, fok, &good_f) ||
          !bool_and(p, at, all_ok, good_f, &all_ok))
        return false;
      value[k] = fv.reg;
    }
  }
  if (top_level && verdict == MEMBERS)
    return fail(p, 246, where, "a model is a struct with ok: Bool");
  Value dval, cnt, match_cnt;
  if (!kconst(p, U64, depth, at, &dval))
    return false;
  Value cargs[4] = {bytes, from, to, dval};
  if (!library_call(p, USE_MODEL, "check_object", cargs, 4, at, &cnt))
    return false;
  match_cnt = cnt;
  if (!combine(p, EQ, at, &match_cnt, &seen) ||
      !bool_and(p, at, all_ok, match_cnt, ok_out))
    return false;
  if (top_level)
    value[verdict] = ok_out->reg;
  return make_struct(p, t, at, value, out);
}

bool decoded(Parser *p, Span at, Value *bytes, Value *out) {
  unsigned char t;
  const Span where = p->tok;
  if (!type(p, &t) || (p->kind != ',' && !need(p, ')')))
    return false;
  Value zero, length, ok;
  Inst li = {.op = LEN, .type = U64, .at = at, .n = 1};
  li.arg[0] = bytes->reg;
  return kconst(p, U64, 0, at, &zero) && emit(p, li, &length) &&
         decode_object(p, t, *bytes, zero, length, 0, true, where, at, out,
                       &ok);
}

static bool put_u32_le(unsigned char *dst, unsigned v) {
  dst[0] = (unsigned char)(v & 0xffu);
  dst[1] = (unsigned char)((v >> 8) & 0xffu);
  dst[2] = (unsigned char)((v >> 16) & 0xffu);
  dst[3] = (unsigned char)((v >> 24) & 0xffu);
  return true;
}

bool model_fresh_buf(Parser *p, uint32_t buf_reg, bool lend, Span at,
                     Value *out) {
  Access bm = {
      .base = buf_reg, .elem = U8, .root = buf_reg, .lend = lend, .at = at};
  return all_of(p, &bm, at, out);
}

static bool fresh_buf(Parser *p, uint32_t buf_reg, bool lend, Span at,
                      Value *out) {
  return model_fresh_buf(p, buf_reg, lend, at, out);
}

bool diagnosed(Parser *p, Span at, Value *bytes, Value *out) {
  unsigned char t;
  const Span where = p->tok;
  if (!type(p, &t) || (p->kind != ',' && !need(p, ')')))
    return false;
  if (!is_struct(p->ir, t))
    return fail(p, 246, where, "a model is a struct with ok: Bool");
  const Type d = p->ir->types[t - TYPE_FIRST];
  Frontend *f = p->front;
  unsigned ok_sym;
  if (!known_name(p, "ok", &ok_sym))
    return false;
  /* Precompute packed field name table and offset table for exact paths. */
  unsigned char name_bytes[MEMBERS * 64];
  unsigned char off_bytes[(MEMBERS + 1) * 4];
  unsigned npos = 0;
  put_u32_le(off_bytes, 0);
  for (unsigned k = 0; k < d.count; k++) {
    const Name *nm = &f->names.name[p->ir->field_name[d.first + k]];
    if (npos + nm->length > sizeof name_bytes)
      return fail(p, 2, where, "field name table limit");
    memcpy(name_bytes + npos, nm->text, nm->length);
    npos += nm->length;
    put_u32_le(off_bytes + (k + 1) * 4, npos);
  }
  Value names_arr, offs_arr, names_v, offs_v;
  Access na = {.elem = U8, .at = at}, oa = {.elem = U8, .at = at};
  if (!named_array(p, name_bytes, npos, at, &names_arr.reg) ||
      !named_array(p, off_bytes, ((unsigned)d.count + 1u) * 4u, at,
                   &offs_arr.reg))
    return false;
  na.base = na.root = names_arr.reg;
  oa.base = oa.root = offs_arr.reg;
  if (!all_of(p, &na, at, &names_v) || !all_of(p, &oa, at, &offs_v))
    return false;
  Value zero, one, two, none_v, length, fault, c0, c5, c6, c7, c9;
  if (!kconst(p, U64, 0, at, &zero) || !kconst(p, U64, 1, at, &one) ||
      !kconst(p, U64, 2, at, &two) ||
      !kconst(p, U64, 0xffffffffu, at, &none_v) ||
      !kconst(p, U8, 0, at, &c0) || !kconst(p, U8, 5, at, &c5) ||
      !kconst(p, U8, 6, at, &c6) || !kconst(p, U8, 7, at, &c7) ||
      !kconst(p, U8, 9, at, &c9))
    return false;
  Inst li = {.op = LEN, .type = U64, .at = at, .n = 1};
  li.arg[0] = bytes->reg;
  if (!emit(p, li, &length))
    return false;
  Value fargs[4] = {*bytes, zero, length, zero};
  if (!library_call(p, USE_MODEL, "object_fault", fargs, 4, at, &fault))
    return false;
  uint32_t c_slot, i_slot, k_slot, seen_slot;
  if (!new_slot(p, U8, at, &c_slot) || !new_slot(p, U64, at, &i_slot) ||
      !new_slot(p, U64, at, &k_slot) || !new_slot(p, U64, at, &seen_slot) ||
      !store(p, c_slot, fault.reg, at) || !store(p, i_slot, zero.reg, at) ||
      !store(p, k_slot, zero.reg, at) || !store(p, seen_slot, zero.reg, at))
    return false;
  /* Check each field when the outer object itself parsed cleanly. */
  for (unsigned k = 0; k < d.count; k++) {
    const unsigned fidx = d.first + k;
    const unsigned char ft = p->ir->field_type[fidx];
    const uint8_t fkind = f->field_kind[fidx];
    if (ft == BOOL && p->ir->field_name[fidx] == ok_sym)
      continue;
    Value cur_c, still_ok, key, info, st, en, kd, fd, fk, is_miss, is_pres;
    if (!load_slot(p, c_slot, U8, at, &cur_c) ||
        !kconst(p, U64, k + 1, at, &fk) || !field_key(p, fidx, at, &key))
      return false;
    still_ok = cur_c;
    if (!combine(p, EQ, at, &still_ok, &c0))
      return false;
    Value args[4] = {*bytes, zero, length, key};
    if (!library_call(p, USE_MODEL, "field_info", args, 4, at, &info) ||
        !field_of(p, info, 0, U64, at, &st) ||
        !field_of(p, info, 1, U64, at, &en) ||
        !field_of(p, info, 2, U64, at, &kd) ||
        !field_of(p, info, 3, U64, at, &fd))
      return false;
    is_miss = fd;
    is_pres = fd;
    if (!combine(p, EQ, at, &is_miss, &zero) ||
        !combine(p, EQ, at, &is_pres, &two))
      return false;
    const unsigned br0 = p->block;
    close_block(p, BRANCH, still_ok.reg, at);
    if (!open_block(p, at))
      return false;
    p->ir->blocks[br0].to = p->block;
    if (fkind != 3) {
      Value dummy, ok_f;
      if (!decode_value(p, ft, fkind == 1, f->field_bound[fidx], *bytes, st, en,
                        kd, 0, where, at, &dummy, &ok_f))
        return false;
      if (ft == BUFFER + U8 ||
          (is_struct(p->ir, ft) &&
           p->layout.type[ft - TYPE_FIRST].buffers != 0)) {
        p->temp[p->ntemps++] = dummy.reg;
        if (!drop_temps(p, p->ntemps - 1, at))
          return false;
      }
      Value s_now;
      if (!load_slot(p, seen_slot, U64, at, &s_now) ||
          !combine(p, ADD, at, &s_now, &one) ||
          !store(p, seen_slot, s_now.reg, at))
        return false;
      const unsigned bm = p->block;
      close_block(p, BRANCH, is_miss.reg, at);
      if (!open_block(p, at))
        return false;
      p->ir->blocks[bm].to = p->block;
      if (!store(p, c_slot, c5.reg, at) || !store(p, k_slot, fk.reg, at))
        return false;
      const unsigned jm = p->block;
      close_block(p, JUMP, 0, at);
      if (!open_block(p, at))
        return false;
      p->ir->blocks[bm].other = p->block;
      const unsigned bt = p->block;
      close_block(p, BRANCH, ok_f.reg, at);
      if (!open_block(p, at))
        return false;
      p->ir->blocks[bt].other = p->block;
      Value bad_code = c7;
      if (is_struct(p->ir, ft) && f->type_meta[ft - TYPE_FIRST] == 2) {
        const unsigned char inner = (unsigned char)f->type_inner[ft - TYPE_FIRST];
        Value lim_v, dep_v, bad_i = none_v;
        if (!kconst(p, U64, f->field_bound[fidx], at, &lim_v) ||
            !kconst(p, U64, 1, at, &dep_v))
          return false;
        if (inner == BUFFER + U8) {
          Value ba[5] = {*bytes, st, en, lim_v, dep_v};
          if (!library_call(p, USE_MODEL, "find_bad_text_index", ba, 5, at,
                            &bad_i))
            return false;
        } else if (inner == BOOL) {
          Value ba[5] = {*bytes, st, en, lim_v, dep_v};
          if (!library_call(p, USE_MODEL, "find_bad_bool_index", ba, 5, at,
                            &bad_i))
            return false;
        } else if (is_integer(inner) && !is_signed(inner)) {
          Value hi;
          if (!kconst(p, U64, top_of(inner), at, &hi))
            return false;
          Value ba[6] = {*bytes, st, en, lim_v, hi, dep_v};
          if (!library_call(p, USE_MODEL, "find_bad_u64_index", ba, 6, at,
                            &bad_i))
            return false;
        } else if (is_integer(inner) && is_signed(inner)) {
          Value hi, lo;
          if (!kconst(p, I64, top_of(inner), at, &hi) ||
              !kconst(p, I64, ~top_of(inner), at, &lo))
            return false;
          Value ba[7] = {*bytes, st, en, lim_v, hi, lo, dep_v};
          if (!library_call(p, USE_MODEL, "find_bad_i64_index", ba, 7, at,
                            &bad_i))
            return false;
        } else if (is_struct(p->ir, inner)) {
          Value lc_args[5] = {*bytes, st, en, lim_v, dep_v}, cnt, zi, ok_s_v;
          if (!library_call(p, USE_MODEL, "list_count", lc_args, 5, at, &cnt) ||
              !kconst(p, U64, 0, at, &zi))
            return false;
          uint32_t li_slot, lb_slot;
          Value bad_c = cnt;
          if (!new_slot(p, U64, at, &li_slot) ||
              !new_slot(p, U64, at, &lb_slot) ||
              !store(p, li_slot, zi.reg, at) ||
              !store(p, lb_slot, none_v.reg, at) ||
              !combine(p, NE, at, &bad_c, &none_v))
            return false;
          const unsigned l_in = p->block;
          close_block(p, JUMP, 0, at);
          if (!open_block(p, at))
            return false;
          const unsigned l_hdr = p->ir->blocks[l_in].to = p->block;
          Value cur_li, cur_lb, keep_li, keep_lb, go_l;
          if (!load_slot(p, li_slot, U64, at, &cur_li) ||
              !load_slot(p, lb_slot, U64, at, &cur_lb))
            return false;
          keep_li = cur_li;
          keep_lb = cur_lb;
          Value go_idx;
          if (!combine(p, LT, at, &keep_li, &cnt) ||
              !combine(p, EQ, at, &keep_lb, &none_v) ||
              !bool_and(p, at, keep_li, keep_lb, &go_idx) ||
              !bool_and(p, at, bad_c, go_idx, &go_l))
            return false;
          const unsigned l_br = p->block;
          close_block(p, BRANCH, go_l.reg, at);
          if (!open_block(p, at))
            return false;
          p->ir->blocks[l_br].to = p->block;
          Value ia[4] = {*bytes, st, en, cur_li}, sp_i, ist, ien, ds_i, eok;
          if (!library_call(p, USE_MODEL, "list_item", ia, 4, at, &sp_i) ||
              !field_of(p, sp_i, 0, U64, at, &ist) ||
              !field_of(p, sp_i, 1, U64, at, &ien) ||
              !decode_object(p, inner, *bytes, ist, ien, 1, false, where, at,
                             &ds_i, &eok))
            return false;
          if (p->layout.type[inner - TYPE_FIRST].buffers != 0) {
            p->temp[p->ntemps++] = ds_i.reg;
            if (!drop_temps(p, p->ntemps - 1, at))
              return false;
          }
          const unsigned l_ok = p->block;
          close_block(p, BRANCH, eok.reg, at);
          if (!open_block(p, at))
            return false;
          p->ir->blocks[l_ok].other = p->block;
          if (!store(p, lb_slot, cur_li.reg, at))
            return false;
          const unsigned l_bad = p->block;
          close_block(p, JUMP, 0, at);
          if (!open_block(p, at))
            return false;
          p->ir->blocks[l_ok].to = p->ir->blocks[l_bad].to = p->block;
          if (!load_slot(p, li_slot, U64, at, &ok_s_v) ||
              !combine(p, ADD, at, &ok_s_v, &one) ||
              !store(p, li_slot, ok_s_v.reg, at))
            return false;
          const unsigned l_bk = p->block;
          close_block(p, JUMP, 0, at);
          if (!open_block(p, at))
            return false;
          p->ir->blocks[l_bk].to = l_hdr;
          p->ir->blocks[l_br].other = p->block;
          if (!load_slot(p, lb_slot, U64, at, &bad_i))
            return false;
        }
        Value has_idx = bad_i;
        if (!combine(p, NE, at, &has_idx, &none_v))
          return false;
        const unsigned bi = p->block;
        close_block(p, BRANCH, has_idx.reg, at);
        if (!open_block(p, at))
          return false;
        p->ir->blocks[bi].to = p->block;
        if (!store(p, i_slot, bad_i.reg, at))
          return false;
        Value over = bad_i;
        if (!combine(p, GE, at, &over, &lim_v))
          return false;
        const unsigned bo = p->block;
        close_block(p, BRANCH, over.reg, at);
        if (!open_block(p, at))
          return false;
        p->ir->blocks[bo].to = p->block;
        if (!store(p, c_slot, c9.reg, at))
          return false;
        const unsigned jo = p->block;
        close_block(p, JUMP, 0, at);
        if (!open_block(p, at))
          return false;
        p->ir->blocks[bo].other = p->block;
        if (!store(p, c_slot, c7.reg, at))
          return false;
        const unsigned jn = p->block;
        close_block(p, JUMP, 0, at);
        if (!open_block(p, at))
          return false;
        p->ir->blocks[bi].other = p->block;
        if (!store(p, c_slot, bad_code.reg, at))
          return false;
        const unsigned jbi = p->block;
        close_block(p, JUMP, 0, at);
        if (!open_block(p, at))
          return false;
        p->ir->blocks[jo].to = p->ir->blocks[jn].to = p->ir->blocks[jbi].to =
            p->block;
      } else if (!store(p, c_slot, bad_code.reg, at))
        return false;
      if (!store(p, k_slot, fk.reg, at))
        return false;
      const unsigned jt = p->block;
      close_block(p, JUMP, 0, at);
      if (!open_block(p, at))
        return false;
      p->ir->blocks[br0].other = p->ir->blocks[jm].to =
          p->ir->blocks[bt].to = p->ir->blocks[jt].to = p->block;
    } else {
      const unsigned char inner = (unsigned char)f->field_inner[fidx];
      Value dummy, ok_f;
      if (!decode_value(p, inner, inner == BUFFER + U8, 0, *bytes, st, en, kd,
                        0, where, at, &dummy, &ok_f))
        return false;
      if (inner == BUFFER + U8 ||
          (is_struct(p->ir, inner) &&
           p->layout.type[inner - TYPE_FIRST].buffers != 0)) {
        p->temp[p->ntemps++] = dummy.reg;
        if (!drop_temps(p, p->ntemps - 1, at))
          return false;
      }
      const unsigned bm = p->block;
      close_block(p, BRANCH, is_miss.reg, at);
      if (!open_block(p, at))
        return false;
      p->ir->blocks[bm].other = p->block;
      Value s_now;
      if (!load_slot(p, seen_slot, U64, at, &s_now) ||
          !combine(p, ADD, at, &s_now, &one) ||
          !store(p, seen_slot, s_now.reg, at))
        return false;
      Inst bad_i = {.op = NOT, .type = BOOL, .at = at, .n = 1};
      bad_i.arg[0] = ok_f.reg;
      Value nb;
      if (!emit(p, bad_i, &nb))
        return false;
      Value bad_opt;
      if (!bool_and(p, at, is_pres, nb, &bad_opt))
        return false;
      const unsigned bt = p->block;
      close_block(p, BRANCH, bad_opt.reg, at);
      if (!open_block(p, at))
        return false;
      p->ir->blocks[bt].to = p->block;
      if (!store(p, c_slot, c7.reg, at) || !store(p, k_slot, fk.reg, at))
        return false;
      const unsigned jt = p->block;
      close_block(p, JUMP, 0, at);
      if (!open_block(p, at))
        return false;
      p->ir->blocks[br0].other = p->ir->blocks[bm].to =
          p->ir->blocks[bt].other = p->ir->blocks[jt].to = p->block;
    }
  }
  /* If all fields passed but extra unknown keys exist, report code 6. */
  Value cur_c, s_now, total_n, ok_final, extra;
  if (!load_slot(p, c_slot, U8, at, &cur_c) ||
      !load_slot(p, seen_slot, U64, at, &s_now) ||
      !library_call(p, USE_MODEL, "check_object", fargs, 4, at, &total_n))
    return false;
  ok_final = cur_c;
  extra = total_n;
  if (!combine(p, EQ, at, &ok_final, &c0) ||
      !combine(p, NE, at, &extra, &s_now))
    return false;
  Value is_extra;
  if (!bool_and(p, at, ok_final, extra, &is_extra))
    return false;
  const unsigned be = p->block;
  close_block(p, BRANCH, is_extra.reg, at);
  if (!open_block(p, at))
    return false;
  p->ir->blocks[be].to = p->block;
  if (!store(p, c_slot, c6.reg, at))
    return false;
  const unsigned je = p->block;
  close_block(p, JUMP, 0, at);
  if (!open_block(p, at))
    return false;
  p->ir->blocks[be].other = p->ir->blocks[je].to = p->block;
  Value fc, fi, fk_out, path_t, is_ok;
  if (!load_slot(p, c_slot, U8, at, &fc) ||
      !load_slot(p, i_slot, U64, at, &fi) ||
      !load_slot(p, k_slot, U64, at, &fk_out))
    return false;
  Value p_args[3] = {names_v, offs_v, fk_out}, path_v;
  const unsigned temps = p->ntemps;
  if (!library_call(p, USE_MODEL, "field_text_name", p_args, 3, at, &path_t))
    return false;
  p->temp[p->ntemps++] = path_t.reg;
  if (!fresh_buf(p, path_t.reg, false, at, &path_v))
    return false;
  is_ok = fc;
  if (!combine(p, EQ, at, &is_ok, &c0))
    return false;
  Value ma[4] = {is_ok, fc, fi, path_v};
  return library_call(p, USE_MODEL, "diag_make", ma, 4, at, out) &&
         drop_temps(p, temps, at);
}

bool model_decode_object(Parser *p, unsigned char t, Value bytes, Value from,
                         Value to, unsigned depth, Span where, Span at,
                         Value *out, Value *ok_out) {
  return decode_object(p, t, bytes, from, to, depth, false, where, at, out,
                       ok_out);
}
