# Plants one defect at a time in a copy of the sources and requires a suite to
# notice it. Each one breaks in one place a rule about owning structs, separate
# loans, modules, generic instances, numbers without a suffix, byte literals,
# storage lent whole, the standard streams, arguments and files, sockets, native
# code, its memory and its witness, libraries, copies of bytes, calls that need no
# code, files that no linker made, code for ARM64, and the library for HTTP with its server.
# A defect whose text is no longer in the sources is an error too, so the list follows the
# code. Run from the root of a clone on Linux x86_64, and with system=ON on macOS,
# where it plants only those that need that system. exhaustive.yml does both.
#
#   cmake -Dwork=DIR [-Dpart=N -Dparts=M] [-Donly=NUMBER;...] [-Dattribute=ON]
#     [-Dhistory=FILE] [-Dsystem=ON]
#     -P tests/defects.cmake
#
# DIR must not exist. Parts can run at the same time in different directories.
# DIR/results.tsv gets the result of each defect, by its number.
# DIR/history.tsv gets the suite that noticed each defect. FILE is such a file of
# an earlier run, and tests/harness.cmake says how it is used.
#
# A defect counts as noticed by the suites of its kind, up to the first that
# fails. That first one says nothing about the others. With attribute=ON every
# registered suite then also runs against each defect, and DIR/attribution.tsv
# gets its number, file and all that failed. That takes minutes for each defect,
# so choose some with only=, and jobs=N for how many run at once. It changes no
# verdict.
cmake_minimum_required(VERSION 4.5)
get_filename_component(root "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
if(NOT work OR EXISTS "${work}")
  message(FATAL_ERROR "work must name a directory that does not exist")
endif()
get_filename_component(work "${work}" ABSOLUTE)
if(NOT parts)
  set(part 0)
  set(parts 1)
endif()
foreach(entry CMakeLists.txt cmake tooling compiler interpreter include runtime driver tests examples benchmarks schemas)
  file(COPY "${root}/${entry}" DESTINATION "${work}/src")
endforeach()
set(build "${work}/build")
include("${CMAKE_CURRENT_LIST_DIR}/harness.cmake")
step("${CMAKE_COMMAND}" -S "${work}/src" -B "${build}" -DCMAKE_BUILD_TYPE=Release)
set(direct context edition whole compose hostile separate flow modules streams access network forged_network bulk)
set(code bulk spared image reach facts reciprocal forged forged_memory forged_streams forged_access streams_generated access_generated access_programs guard heap abi witness witness_1 witness_2 native_code oom direct driver mutants_files mutants_types mutants_owners runtime_0 runtime_4
  forged_network network_generated library library_programs)
set(served http network_programs)
set(netx netx)
set(wasm wasm command wasm_host wasm_modules) # the last two need an engine
find_program(NODE node)
if(NOT NODE)
  list(REMOVE_ITEM wasm wasm_host wasm_modules)
endif()
set(targets context_test edition_test whole_test guard_test compose_test hostile_test separate_test flow_test modules_test
  compose_generated generated_tool native_test witness_test forged_test mutant_test driver_test
  oom_test reach_test forged_memory_test heap_test abi_test reciprocal_test facts_test runtime_test
  streams_test forged_streams_test streams_generated closed_probe erydan
  access_test forged_access_test access_generated network_test forged_network_test network_generated
  library_test dylib_test bulk_test spared_test image_test http_test network_client netx_test
  wasm_test wasm_generated command_test stage)
list(PREPEND code macho darwin kept arm64 inline) # they take a second or two
list(APPEND targets macho_test darwin_test kept_test arm64_test inline_test)
if(CMAKE_HOST_SYSTEM_NAME STREQUAL "Linux")
  list(APPEND targets access_faults starved elf_linked_test)
  list(PREPEND code elf_linked)
else() # these need that system, and a defect that only they notice survives here
  list(REMOVE_ITEM code oom mutants_files mutants_types mutants_owners)
  list(REMOVE_ITEM targets oom_test mutant_test)
  list(PREPEND code macho_programs macho_netx)
  list(APPEND targets macho_netx_test)
endif()
prepare()

# The proof that two loans are apart.
set(f compiler/ir/separate.c)
plant(${f} "bool least = s.number >= 0" "bool least = true")
plant(${f} "least &= s.count[k] >= 0" "least &= true")
plant(${f} "i->op == ADD ? part[k].sign : -part[k].sign" "part[k].sign")
plant(${f} "if (i->op == STORE)
        last[i->target - o->f->slot] = NONE" "if (i->op == STORE)
        (void)last")
plant(${f} "*first < p->blocks[b].first" "false")
plant(${f} "i->arg[0] == (origin & ORIGIN_REG)" "true")
plant(${f} "(origin & ORIGIN_REG) == (also & ORIGIN_REG)" "origin == also")
plant(${f} "i->value <= UINT32_MAX" "true")
plant(${f} "bool taken = is_owner(p, o->layout, parameter[a].type)" "bool taken = false")
plant(${f} "!other && !reference(parameter[b].type)" "!other && parameter[b].type != LOAN")
# Ownership and windows on every path.
set(f compiler/ir/flow.c)
plant(${f} "if (!has(set, r - o->f->first))
      return false;
    give(o, set, r);" "give(o, set, r);")
plant(${f} "return false;
    give(o, set, r);" "return false;")
plant(${f} "give(o, set, i->arg[1]);
  unsigned n" "unsigned n")
plant(${f} "written(o, set + o->facts, base | k << ORIGIN_BITS)" "(void)base")
plant(${f} "for (unsigned k = place.buffer; k < place.buffer + n; k++)" "for (unsigned k = 0; k < n; k++)")
plant(${f} "if (o->root[r] == origin)" "if (true)")
plant(${f} "o->root[i->arg[0]] | (unsigned)i->target << ORIGIN_BITS" "o->root[i->arg[0]]")
plant(${f} "origin |= (unsigned)i->target << ORIGIN_BITS" "(void)0")
plant(${f} "(o->structs && type >= TYPE_FIRST && is_owner(o->p, o->layout, type))" "(o->structs && false)")
# Uses are checked on every visit, and changed facts bring another visit.
plant(${f} "if (!ready(o, set, stale, first, i))" "if (!o->p && !ready(o, set, stale, first, i))")
plant(${f} "else if (!meet(o, in, out))" "else if (meet(o, in, out) || true)")
plant(${f} "(o->owners && !agree(o, owned_, in, out))" "(o->owners && !agree(o, owned_, in, in))")
# The shape of each instruction.
set(f compiler/ir/rules.c)
plant(${f} "is_value(p, member) && !is_owner(p, l, member)" "is_value(p, member)")
plant(${f} "p->ins[r].elem == type - BUFFER" "true")
plant(${f} "i->op != MAKE && is_owner(p, l, type)" "false")
plant(${f} "return !i->target && (writable(s)" "return (writable(s)")
# Layout, which the other stages share.
set(f compiler/ir/layout.c)
plant(${f} "l->buffer[j] = (unsigned char)buffers" "l->buffer[j] = 0")
plant(${f} ".size = is_primitive(t - BUFFER) ? HANDLE_BYTES : 0" ".size = HANDLE_BYTES")
# The language itself.
set(f compiler/frontend/apart.c)
plant(${f} "h.add + l.less > l.add + h.less" "false")
plant(${f} "*found = UINT32_MAX" "(void)found")
plant(${f} "if (i->op == STORE && i->target == ins[reg].target)
      break;" "")
set(f compiler/frontend/owner.c)
plant(${f} "n && viewed_parts(p, b->index, part, n)" "n && false")
plant(${f} "for (unsigned k = p->nowners; k > from; k--)
    if (keeps(p, k - 1) && !drop(p, k - 1, at))" "for (unsigned k = from; k < p->nowners; k++)
    if (keeps(p, k) && !drop(p, k, at))")
# Execution.
set(f interpreter/owning.c)
plant(${f} "while (n > 0)
    discard(m, &part[--n]);" "for (unsigned k = 0; k < n; k++)
    discard(m, &part[k]);")
plant(${f} "discard_all(m, part + where.buffer, s.buffers)" "(void)discard_all")
plant(${f} "to[k] = give(&from[k])" "to[k] = from[k]")
plant(${f} "x > high || high > b->n" "x > high")
set(f compiler/backend/c/storage.c)
plant(${f} "for (unsigned k = first + n; k > first; k--)" "for (unsigned k = first + 1; k <= first + n; k++)")
plant(${f} "release_parts(u, base, at.buffer, shape_of(u->p, u->layout, want).buffers)" "(void)release_parts")
plant(${f} "u->root[base] + at.buffer" "u->root[base]")
plant(${f} "ery_root[%u]=ery_root[%u];ery_root[%u]=0;" "ery_root[%u]=ery_root[%u];(void)ery_root[%u];")

# Modules: who may call whom, and one identity for each name and instance.
set(f compiler/ir/rules.c)
plant(${f} "(!g->shared ||" "(false ||")
plant(${f} "!imported(p, f->module, g->module)))" "false))")
set(f compiler/ir/graph.c)
plant(${f} "if (imported(p, m, other))" "if (false)")
plant(${f} "if (same_types(p, &p->f[k], &p->f[j - 1]))" "if (false && same_types(p, &p->f[k], &p->f[j - 1]))")
plant(${f} "!p->f[k].specialized ||" "false ||")
plant(${f} "if (!type && p->f[k].specialized && ++specialized > SPECIALIZATIONS)" "if (false && !type && p->f[k].specialized && ++specialized > SPECIALIZATIONS)")
set(f compiler/ir/validate.c)
plant(${f} "if (depth[k] > CALL_DEPTH)" "if (false)")
plant(${f} "p->count > p->cap.ins ||" "")
set(f compiler/frontend/scope.c)
plant(${f} "else if (!found->shared)" "else if (false)")
set(f compiler/frontend/link.c)
plant(${f} "if (open[j])" "if (false)")
set(f compiler/frontend/call.c)
plant(${f} "n->generic == generic &&" "false &&")
plant(${f} "!(p->front->generic[p->as->generic].callable >> item.ordinal & 1)" "false")
set(f compiler/frontend/parser.c)
plant(${f} "if (declared(r, t) && hidden(p->front, t, (unsigned)g->module))" "if (false && declared(r, t) && hidden(p->front, t, (unsigned)g->module))")
set(f compiler/frontend/statement.c)
plant(${f} "variable(&p->types, p->ordinal, RESULT, OWNED)" "variable(&p->types, p->ir->nf, RESULT, OWNED)")
plant(${f} "variable(&p->types, p->ordinal, RESULT_ELEMENT, PRIMITIVE)" "variable(&p->types, p->ir->nf, RESULT_ELEMENT, PRIMITIVE)")
# Numbers whose uses decide their type.
set(f compiler/semantic/infer.c)
plant(${f} "next & CANDIDATES ? next | (was & PREFERS) : next" "next + (was & 0)")
plant(${f} "t->cell[first - OPEN] | t->cell[second - OPEN]" "t->cell[first - OPEN]")
plant(${f} "negative ? (uint32_t)SIGNED : PREFERS | INTEGER" "PREFERS | INTEGER")
plant(${f} "? canonical(term, i->value)" "? true")
plant(${f} "i->value <= type_mask(term) - type_sign(term)" "i->value <= type_mask(term)")
plant(${f} "i->type = preferred(t, term_of(k, x));" "i->type = decided(t, term_of(k, x));")
plant(${f} "(f->returns = preferred(t, term_of(k, RESULT)))" "(f->returns = decided(t, term_of(k, RESULT)))")
set(f compiler/frontend/parser.c)
plant(${f} "        rewind_to(f, m, &start);" "        (void)start;")
plant(${f} "  f->ninstance = m->ninstance;" "")
plant(${f} "  f->cells = m->cells;" "")
set(f compiler/frontend/function.c)
plant(${f} "if (!complete && p->mismatch)" "if (false)")
set(f compiler/frontend/call.c)
plant(${f} "preferred(&p->types, args[x].type)" "fixed(p, args[x].type)")
# Storage lent whole by its name.
plant(${f} "t == VIEW || t == LOAN" "t == VIEW || t == LOAN || t == HEAP")
plant(${f} "&& names_whole(p)" "")
plant(${f} "    return false;
  p->whole = false;" "    return false;")
set(f compiler/frontend/generic.c)
plant(${f} "p->kind == '[' && !own" "p->kind == '[' || own")
set(f compiler/frontend/access.c)
plant(${f} "a.lend = b->type == OWN ? b->mut : b->mut || b->lend;" "a.lend = true;")
plant(${f} "a.root = origin_of(b->index, part);" "a.root = b->index;")
plant(${f} "  if (moved_away(p, &b, at))
    return false;
  Access a = reach" "  Access a = reach")
# Byte literals.
set(f compiler/frontend/storage.c)
plant(${f} "  a.lend = !text;" "  a.lend = true;")
plant(${f} "w = literal_byte(p, s, &value);
    if (!cells(p, 1, at) ||" "w = literal_byte(p, s, &value);
    if (")
plant(${f} "    p->front->cells++;
  }
  advance(p);" "  }
  advance(p);")
set(f compiler/frontend/statement.c)
plant(${f} "value && b.mut && p->kind == TK_BYTES" "false")
set(f compiler/frontend/lexer.c)
plant(${f} "c >= ' ' && c <= '~'" "c >= ' '")
plant(${f} "i < n && s[i] != '\\n' && s[i] != '\\r'; i = next" "i < n && s[i] != '\\n'; i = next")
plant(${f} "    if (*next == n)
      return 239;
    c = s[*next];" "    c = s[*next];")
# The loader's confinement.
set(f driver/modules.c)
plant(${f} "O_RDONLY | O_NOFOLLOW |" "O_RDONLY |")
plant(${f} "ok = seen[k].device != st.st_dev || seen[k].file != st.st_ino;" "ok = true;")
plant(${f} "return matches == 1 && spelled;" "return true;")
# The witness of native code: what holds on entry to a block and at every step.
set(f compiler/backend/check/witness.c)
plant(${f} "c->values != values || c->blocks != f->block_end - f->block" "c->blocks != f->block_end - f->block")
plant(${f} "c->values != values || c->blocks != f->block_end - f->block" "c->values != values")
plant(${f} "p.value != want[k]" "want[k] > UINT32_MAX")
plant(${f} "p.reg != argument_register[k]" "false")
plant(${f} "(int64_t)to + n + p.distance != last" "false")
plant(${f} "if (!n || p.kind != shape[k])" "if (!n || !shape[k])")
plant(${f} "!d.distance &&
         code[5] == 0xcc" "!d.distance")
plant(${f} "c->links[w->link].target != LINK_TRAP" "false")
plant(${f} "if (block == w->f->block)" "if (false)")
plant(${f} "*place != cell->term" "false")
plant(${f} "terms_clear(&w->terms);
  w->stamp++;" "terms_clear(&w->terms);")
plant(${f} "w->flags.by = F_NONE;" "(void)0;")
plant(${f} "return w->linked == c->nlinks || refuse(w, \"a link belongs to no call\")" "return true")
# The order of the blocks, and constants that a loop keeps.
plant(${f} "w->position[b] != c->blocks || (!n && b)" "w->position[b] != c->blocks")
plant(${f} "b >= c->blocks || w->position[b] != c->blocks ||" "b >= c->blocks ||")
plant(${f} "w->reg[s->reg] != t_constant(&w->terms, s->value)))" "false))")
plant(${f} "    if (!usable(w, s->reg) || w->reg[s->reg])" "    if (!usable(w, s->reg))")
plant(${f} "if (!c->steady[n].first)" "if (false)")
plant(${f} "return block >= s->first && block <= s->last;" "return block == s->first;")
# What the machine does.
set(f compiler/backend/check/machine.c)
plant(${f} "!memcmp(code, shortest, sizeof shortest)" "!memcmp(code, shortest, 10)")
plant(${f} "  w->reg[R_DX] = t_constant(&w->terms, 0);
  return divide(w, &plain);" "  w->reg[R_DX] = t_constant(&w->terms, 1);
  return divide(w, &plain);")
plant(${f} "(!is_kept(r) || saves(w, r))" "(saves(w, r) || true)")
plant(${f} "return word >= w->saved && word < w->depth &&" "return word < w->depth &&")
plant(${f} "(word >= w->marked || !w->area[word])" "(word >= w->marked || word)")
plant(${f} "own(w, w->depth - 1 - word) && cell->stamp == w->stamp" "own(w, w->depth - 1 - word)")
plant(${f} "word > w->depth && word - w->depth - 1 < w->leaving" "word > w->depth")
plant(${f} "if (word < w->arriving || word < w->leaving) {" "if (word < 1000) {")
plant(${f} "if (w->above[word].stamp == w->stamp)" "if (true)")
plant(${f} "return offset >= 0 && offset % 8 == 0;" "return true;")
plant(${f} "test == L || (test == S && b == zero)" "test == L || test == S")
plant(${f} "case F_ADD:
    x = test == O   ? t_is(t, IS_ADD_OVER, a, b)" "case F_ADD:
    x = test == O   ? t_is(t, IS_CARRY, a, b)")
plant(${f} "test == G ? t_not(t, t_is(t, IS_LESS, b, a))" "test == G ? t_is(t, IS_LESS, b, a)")
plant(${f} "return cc & 1 ? t_not(t, x) : x;" "return x;")
plant(${f} "w->reg[R_DX] != (sign ? t_make(t, T_SIGN, x, 0) : t_constant(t, 0))" "false")
plant(${f} "if (!q || !t->node[q].divides)" "if (!q)")
plant(${f} "x = read_operand(w, &d->a);
    y = read_operand(w, &d->b);
    flags(w, F_NONE, 0, 0, 0);" "x = read_operand(w, &d->a);
    y = read_operand(w, &d->b);")
plant(${f} "flags(w, F_SUB, x, y, 0);
    return x && y;" "return x && y;")
plant(${f} "w->c->links[w->link].at != start + 1" "false")
plant(${f} "return d->op == D_PUSH || d->op == D_POP || d->op == D_RET ||
         (d->a.at == AT_REG && d->a.reg == R_SP);" "return d->op == D_POP || d->op == D_RET;")
plant(${f} "is_kept(d.a.reg) && !(d.a.reg == R_15 && w->stateful) &&" "!(d.a.reg == R_15 && w->stateful) &&")
plant(${f} "is_kept(d.a.reg) && !(d.a.reg == R_15 && w->stateful) &&" "is_kept(d.a.reg) &&")
plant(${f} "        !saves(w, d.a.reg)) {" "        true) {")
plant(${f} "d.b.value % WORD == 0 && !gap" "d.b.value % WORD == 0")
plant(${f} "if (gap > PAGE - WORD)" "if (gap > PAGE)")
plant(${f} "gap = d.b.value;" "gap = WORD;")
plant(${f} "d.b.value && d.b.value <= PAGE" "d.b.value")
plant(${f} "if (w->depth % 2 == 0)" "if (false)")
plant(${f} "d.b.value != 8 * (uint64_t)(w->depth - w->saved)" "false")
plant(${f} "d.a.reg != w->kept[--held]" "!held--")
plant(${f} "d.op != D_RET || w->at != w->end" "d.op != D_RET")
plant(${f} "if (!is_kept(r))
      w->reg[r] = 0;" "if (false)
      w->reg[r] = 0;")
plant(${f} "w->frame[w->depth - 1 - n].term = 0;" "(void)n;")
plant(${f} "if (n >= w->depth || !own(w, w->depth - 1 - n))" "if (n >= w->depth)")
plant(${f} "const Cell *cell = &w->frame[w->depth - 1 - word];
  return cell->stamp == w->stamp ? cell->term : 0;" "const Cell *cell = &w->frame[w->depth - 1 - word];
  return cell->term;")
plant(${f} "const Cell *cell = &w->above[n - RESULTS];
  return cell->stamp == w->stamp ? cell->term : 0;" "const Cell *cell = &w->above[n - RESULTS];
  return cell->term;")
plant(${f} "!is_address(t, to) || !is_constant(t, n)" "!is_constant(t, n)")
plant(${f} "w->reg[R_AX] != t_constant(&w->terms, 0)" "!w->reg[R_AX]")
plant(${f} "w->reg[R_DI] = w->reg[R_CX] = 0;" "(void)0;")
plant(${f} "if (copy)
      w->reg[R_SI] = 0;" "")
plant(${f} "d->a.at != AT_REG || !usable(w, d->a.reg)" "d->a.at != AT_REG")
# What EryIR means.
set(f compiler/backend/check/meaning.c)
plant(${f} "e.kind == E_BRANCH && e.when == bad" "e.kind == E_BRANCH")
plant(${f} "e.kind != E_BRANCH || !t_never(&w->terms, e.when)" "e.kind != E_BRANCH")
plant(${f} "why = misreports(w, e.to, code, at);" "why = NULL; (void)code; (void)at;")
plant(${f} "is_signed(type));
  return guard" "true);
  return guard")
plant(${f} "sign ? IS_ADD_OVER : IS_CARRY" "IS_CARRY")
plant(${f} "sign ? IS_SUB_OVER : IS_BELOW" "IS_BELOW")
plant(${f} ": sign         ? IS_MUL_OVER" ": sign         ? IS_HIGH")
plant(${f} "(!constant || !divisor)" "!constant")
plant(${f} "(!constant || divisor == UINT64_MAX)" "!constant")
plant(${f} "count >= bits" "false")
plant(${f} "is_signed(i->elem) ? IS_LESS : IS_BELOW" "IS_BELOW")
plant(${f} "(!was && to == I64 && type_bytes(from) == 8)" "false")
plant(${f} "(!was && is && type_bytes(to) <= type_bytes(from))" "(false && shorter)")
plant(${f} "else if (shorter || (was && !is))" "else if (shorter)")
plant(${f} "e.to != i->target" "false")
plant(${f} "!x || passed(w, words++) != x" "!x || !passed(w, words++)")
plant(${f} "if (type == LOAN)
      changed(w, i->arg[n], 0);
    else if" "if")
plant(${f} "else if (owner_type(w, type))
      give_up(w, i->arg[n]);" "")
plant(${f} "if (owner_type(w, i->type) && holds_owner(w, at))" "if (false)")
plant(${f} "w->address[v] ? NAME_MADE : NAME_RESULT" "NAME_RESULT")
plant(${f} "if (duplicates(w, i))" "if (duplicates(w, i) && false)")
plant(${f} "reference(w->f->returns) && w->f->returns != HEAP" "false")
plant(${f} "if (w->p->ins[i->arg[0]].op != ARRAY && w->p->ins[i->arg[0]].op != COPY)
      return 0;" "")
plant(${f} "return !made ? 0" "return !made && k ? 0")
plant(${f} "if (owner_type(w, w->f->returns))
        give_up(w, b->value);" "")
plant(${f} "return narrow && !sign ? t_extend(t, r, type_bytes(i->type), false) : r;" "return r;")
plant(${f} "return narrow ? t_extend(t, r, type_bytes(i->type), sign) : r;" "return r;")
plant(${f} "(e.kind == E_JUMP && e.to == start && w->at == w->end)" "(e.kind == E_JUMP)")
plant(${f} "return reaches(w, block, taken) && keeps(w, block);" "return (reaches(w, block, taken) || true) && keeps(w, block);")
plant(${f} "return reaches(w, block, taken) && keeps(w, block);" "return reaches(w, block, taken);")
plant(${f} "if (!x || handed(w, k) != x)" "if (!x)")
plant(${f} "return keeps_nothing(w) && epilogue(w);" "return keeps_nothing(w);")
plant(${f} "return keeps_nothing(w) && epilogue(w);" "return epilogue(w);")
plant(${f} "(!straight && e.when != other)" "false")
plant(${f} "return reaches(w, there, straight ? chosen : other) && keeps(w, there) &&" "return keeps(w, there) &&")
plant(${f} "return reaches(w, there, straight ? chosen : other) && keeps(w, there) &&" "return reaches(w, there, straight ? chosen : other) &&")
# Which terms are equal.
set(f compiler/backend/check/term.c)
plant(${f} "UINT64_MAX / t->node[k].value)" "UINT64_MAX / t->node[k].value - 1)")
plant(${f} "c == IS_BELOW ? x < y :" "c == IS_BELOW ? x <= y :")
plant(${f} "i->kind == T_ADD ? by : 0 - by" "by")
plant(${f} "      distance += t->node[i->a].value * scale;" "      distance += t->node[i->a].value;")
plant(${f} "rest->kind != T_SUB || rest->b != h ||" "rest->kind != T_SUB ||")
plant(${f} "half->kind != T_SHR || !holds(t, half->b, 1)" "half->kind != T_SHR")
plant(${f} "reciprocal_divisor(64, m, true, (unsigned)s + 1)" "reciprocal_divisor(64, m, true, (unsigned)s)")
plant(${f} "c != IS_BELOW && c != IS_LESS && c != IS_SUB_OVER" "c != IS_LESS && c != IS_SUB_OVER")
plant(${f} "bytes == 1 && !sign && t->node[x].kind == T_BYTE" "t->node[x].kind == T_BYTE")
plant(${f} "t_constant(t, t->node[b].value - 1)" "b")
plant(${f} "if (!a || is_address(t, a) || is_address(t, b))" "if (!a)")
plant(${f} "if (!x || is_address(t, x))" "if (!x)")
plant(${f} "if (!a || !b || is_address(t, a) || is_address(t, b))" "if (!a || !b)")
plant(${f} "!is_address(t, base) || is_address(t, index)" "!base")
plant(${f} "distance += t->node[index].value * scale;" "distance += t->node[index].value;")
plant(${f} "return intern(t, T_AT + k, base, index, distance);" "return intern(t, T_AT, base, index, distance);")
plant(${f} "return intern(t, T_AT + k, base, index, distance);" "return intern(t, T_AT + k, base, index, 0);")
plant(${f} "return is == IS_BELOW ? x >= y : is == (IS_BELOW ^ 1) && x < y;" "return is == IS_BELOW ? x > y : is == (IS_BELOW ^ 1) && x <= y;")
plant(${f} "(is_constant(t, n->b) && !y)" "is_constant(t, n->b)")
# Which division a multiplication is.
set(f compiler/backend/check/reciprocal.c)
plant(${f} "return above(least, multiple(bits, m, extra, d)) ? 0 : d;" "return d;")
plant(${f} "most = sum(least, power(shift));" "most = sum(least, power(shift + 1));")
plant(${f} "    r = sum(r, more);" "    (void)more;")
plant(${f} "carry += r.word[k] < part;" "(void)part;")
plant(${f} "return a * c + (middle >> 32) + (other >> 32);" "return a * c + (middle >> 32) + (other >> 33);")
# Why a check or a load may be missing.
set(f compiler/backend/check/facts.c)
plant(${f} "if (is_constant(&w->terms, x) && n &&" "if (n &&")
plant(${f} "to < ORDER_NODES && w->norders < ORDERS)" "to < ORDER_NODES)")
plant(${f} "!again && far[0] <= 0;" "!again;")
plant(${f} "UINT64_MAX - w->terms.node[x].value : 0;" "UINT64_MAX : 0;")
plant(${f} "return left < (uint64_t)FAR ? (int64_t)left : FAR;" "return left ? 0 : 0;")
plant(${f} "if (is_constant(&w->terms, b.node))" "if (false)")

plant(${f} "low <= high && high - low >= (uint64_t)k" "low <= high")
plant(${f} "w->dead |= by > 0;" "w->dead |= by >= 0;")
plant(${f} "int64_t by = a.past - b.past + k;" "int64_t by = a.past + b.past + k;")
plant(${f} "w->norders == ORDERS)" "w->norders == ORDERS / 64)")
plant(${f} "return at != UNREACHED && at >= k;" "return at != UNREACHED && at >= k - 1;")
plant(${f} "k += a.past - b.past;" "k -= b.past;")
plant(${f} "(a.node == b.node && k <= 0) ||" "a.node == b.node ||")
plant(${f} "*most = (uint64_t)-w->far[0];" "*most = 0;")
plant(${f} "return x <= UINT64_MAX - y;" "return x < y || x >= y;")
plant(${f} "w->far[n] + room(w, n) >= c.past)" "w->far[n] + room(w, n) >= 0)")
plant(${f} "&& !upper_product(x, y)" "")
plant(${f} "  case IS_BELOW:
    order(w, a, 1, b);" "  case IS_BELOW:
    order(w, a, 2, b);")
plant(${f} "    order(w, b, 0, a);
    break;
  case IS_EQUAL:" "    order(w, b, 1, a);
    break;
  case IS_EQUAL:")
plant(${f} "      order(w, b, 1, a);
    else if (x.node" "      order(w, b, 2, a);
    else if (x.node")
plant(${f} "    return ordered(w, b, 0, a);" "    return ordered(w, b, -1, a);")
plant(${f} "  case IS_BELOW + 1:
    return ordered(w, a, 1, b);" "  case IS_BELOW + 1:
    return ordered(w, a, 0, b);")
plant(${f} "    if (!refuted(w, bad))
      return" "    if (false && refuted(w, bad))
      return")
plant(${f} "      order(w, other, by, r);" "      order(w, other, by + 1, r);")
plant(${f} "    order(w, r, right ? y.past : 0, a);" "    order(w, r, right ? y.past + 1 : 0, a);")
plant(${f} "    order(w, r, 1, b);
    order(w, r, 0, a);" "    order(w, r, 2, b);
    order(w, r, 0, a);")
plant(${f} "void forget_elements(Witness *w) { w->nelements = 0; }" "void forget_elements(Witness *w) { (void)w; }")
plant(${f} "    return t->node[a].value >> 32 == NAME_AREA &&
           t->node[b].value >> 32 == NAME_AREA;" "    return true;")
plant(${f} "index[0] == index[1] &&" "")
plant(${f} "(!wrote || disjoint(&w->terms, e->where, where, bytes))" "(!wrote || disjoint(&w->terms, e->where, where, bytes) || bytes)")
plant(${f} "w->element[k].where == where && w->element[k].type == type" "where && w->element[k].type == type")
plant(${f} "ok = x && y && ordered(w, x, f->k, y);" "ok = x && y;")
plant(${f} "ok = x && y && known_element(w, x, f->type) == y;" "ok = x && y;")
plant(${f} "ok = y && place && *place == y && w->terms.node[q].divides;" "ok = y && place && w->terms.node[q].divides;")

plant(${f} "if (taken)
    assume(w, taken);" "(void)taken;")

# What a call reaches at once, and the order of regions.
set(f compiler/backend/check/together.c)
plant(${f} "type == LOAN && w->p->ins[of].type == VIEW" "type == UNIT")
plant(${f} "(owner && reference(other))" "false")
plant(${f} "if (owner_type(w, other) ||" "if (")
plant(${f} "if (w->root[with - w->f->first] == w->root[of - w->f->first])" "if (false)")
plant(${f} "!disjoint(w, i, n, m))" "false && !disjoint(w, i, n, m))")
plant(${f} "|| d.number < 0)" ")")
plant(${f} "if (d.times[k] < 0)" "if (d.times[k] < -1)")
plant(${f} "sign[n++] = i->op == SUB ? -by : by;" "sign[n++] = by;")
plant(${f} "      if (i->op == STORE)
        *now = NO_WINDOW;" "      if (i->op == STORE)
        ;")
plant(${f} "      w->reading[s] = NO_WINDOW;" "      w->reading[s] = b == f->block ? NO_WINDOW : w->reading[s];")
plant(${f} "made && i->arg[0] - w->f->first == w->root[reg - w->f->first]" "made")
plant(${f} "w->root[a] == w->root[b] && w->part[a] == w->part[b]" "w->root[a] == w->root[b]")
plant(${f} "        if (k == i->target)" "        if (false)")
plant(${f} "if (w->around[i->target] != NO_WINDOW && w->around[i->target] != open)" "if (false)")
plant(${f} "if (!open || open != i->target)" "if (!open)")
plant(${f} "return !open || refuse(" "return true || refuse(")
plant(${f} "if (*next != NO_WINDOW && *next != open)" "if (false)")
plant(${f} "!w->visited[b] && r < block->end; r++)" "!w->visited[b] && r < block->first; r++)")
plant(${f} "if (!i->target || i->target > w->p->nr)" "if (i->target > UINT16_MAX)")
# Where storage lies and which addresses there are.
set(f compiler/backend/check/memory.c)
plant(${f} "words = words_in(w, k) + 1;" "words = words_in(w, k);")
plant(${f} "place - PLACE_FRAME + 1 < w->saved + words" "place - PLACE_FRAME + 1 < words")
plant(${f} "if (*word)" "if (false)")
plant(${f} "8 * (uint64_t)(w->depth - 1 - lowest)" "(lowest ? 8 * (uint64_t)((uint32_t)offset / 8) : 0)")
# Storage, structs and enums as EryIR means them.
set(f compiler/backend/check/storage.c)
plant(${f} "Term x = known_element(w, where, i->type);" "Term x = 0;")
plant(${f} "t_not(t, t_is(t, IS_BELOW, index, length))," "t_is(t, IS_BELOW, length, index),")
plant(${f} "t_never(&w->terms, bad) || passes" "bad || passes")
plant(${f} "t_at(t, address, index, type_bytes(elem), 0)" "t_at(t, address, index, type_bytes(elem) | 8, 0)")
plant(${f} "e.kind != E_READ || e.where != where || e.bytes" "e.kind != E_READ || e.bytes")
plant(${f} "e.bytes != type_bytes(i->type) ||" "false ||")
plant(${f} "e.bytes < 8 && e.sign != is_signed(i->type)" "e.bytes < 8 && false")
plant(${f} "if (e->bytes != bytes)" "if (false)")
plant(${f} "return x == e->value;" "return x;")
plant(${f} "return !((t->node[x].value ^ t->node[e->value].value) &
             UINT64_MAX >> (64 - 8 * bytes));" "return true;")
plant(${f} "if (w->p->ins[i->arg[0]].type == VIEW)" "if (false)")
plant(${f} "e.kind != E_WRITE || e.where != where ||" "e.kind != E_WRITE ||")
plant(${f} "  changed(w, i->arg[0], i->target);
" "")
plant(${f} "!bounds(w, i, OMIT_FIRST, t_is(t, IS_BELOW, high, low), 404) ||" "false ||")
plant(${f} "!bounds(w, i, OMIT_SECOND, t_is(t, IS_BELOW, length, high), 404)" "false")
plant(${f} "if (i->op == BORROW && w->p->ins[i->arg[0]].type == VIEW)" "if (false)")
plant(${f} "t_at(t, address, low, type_bytes(i->elem), 0)" "address")
plant(${f} "t_make(t, T_SUB, high, low)" "high")
plant(${f} "e.value == from && e.count == words" "e.value == from")
plant(${f} "e.value == from && e.count == words" "e.count == words")
plant(${f} "(i->op == COPY ? E_COPY : E_FILL) && e.where == to &&" "(i->op == COPY ? E_COPY : E_FILL) &&")
plant(${f} "if (words > BY_WORD)" "if (words > 1000 * BY_WORD)")
plant(${f} "e.where != t_at(t, from, 0, 1, 8 * done)" "false")
plant(${f} "e.kind != E_WRITE || e.where != t_at(t, to, 0, 1, 8 * done) ||" "e.kind != E_WRITE ||")
plant(${f} "  forget_windows(w, at, ALL_BUFFERS);
  forget_elements(w);" "  forget_elements(w);")
plant(${f} "e.kind != E_CALL || e.to != LINK_ROUTINE(routine)" "e.kind != E_CALL || !(routine + 1)")
plant(${f} "w->reg[R_DI] != n ||" "false ||")
plant(${f} "w->reg[R_SI] != t_constant(t, logarithm(type_bytes(i->elem)))" "(logarithm(8) != 3)")
plant(${f} "w->reg[R_DX] != t_constant(t, half[0])" "false")
plant(${f} "w->reg[R_CX] != t_constant(t, half[1])" "false")
plant(${f} "if (i->op == NEW && holds_owner(w, at))" "if (false)")
plant(${f} "  returned(w, 0);
  forget_windows(w, at, ALL_BUFFERS);
  uint32_t v" "  uint32_t v")
plant(${f} "  forget_windows(w, at, ALL_BUFFERS);
  uint32_t v" "  uint32_t v")
plant(${f} "for (unsigned k = first + n; k-- > first;)" "for (unsigned k = first; k < first + n; k++)")
plant(${f} "if (w->reg[R_DI] != x)" "if (false)")
plant(${f} "      return refuse(w, \"another buffer is released\");
    returned(w, 0);" "      return refuse(w, \"another buffer is released\");")
plant(${f} "if (owner_type(w, w->p->ins[reg].type))
    give_up(w, reg);" "(void)give_up;")
plant(${f} "    if (!known_part(w, reg, v - value_at(w, reg)))
      return false;
  return true;" "    (void)v;
  return true;")
plant(${f} "!whole(w, i->arg[0]) || !whole(w, i->arg[1]) ||" "")
plant(${f} "    forget_windows(w, i->arg[0], first + k);
  return true;" "    (void)k;
  return true;")
plant(${f} "i->op != NEW && owner_type(w, i->type) && holds_owner(w, at)" "false")
plant(${f} "if (i->op == REGION_EXIT)
      close_region(w, i->target);" "")
plant(${f} "i->op == REGION_ENTER ? ROUTINE_ENTER : ROUTINE_LEAVE))
      return false;
    returned(w, 0);" "i->op == REGION_ENTER ? ROUTINE_ENTER : ROUTINE_LEAVE))
      return false;")
plant(${f} "    if (!released(w, i->arg[0], 0, n))
      return false;
    give_up(w, i->arg[0]);" "    if (!released(w, i->arg[0], 0, n))
      return false;")
plant(${f} "if (holds_owner(w, i->arg[0]))
      return refuse(w, \"a buffer is lost to a new one\");" "")
plant(${f} "if (!holds_owner(w, i->arg[0]))" "if (false)")
plant(${f} "run[n - 1].low + run[n - 1].span + 1 == least" "run[n - 1].low + run[n - 1].span + 2 >= least")
# How long storage is there.
set(f compiler/backend/check/lifetime.c)
plant(${f} "buffer == ALL_BUFFERS || w->part[k] == buffer" "buffer == ALL_BUFFERS")
plant(${f} "  forget(w, reg);
  forget_windows(w, reg, ALL_BUFFERS);" "  forget(w, reg);")
plant(${f} "  forget(w, reg);
  forget_windows(w, reg, ALL_BUFFERS);" "  forget_windows(w, reg, ALL_BUFFERS);")
plant(${f} "w->p->ins[w->f->first + k].target == region" "w->p->ins[w->f->first + k].target > region")
plant(${f} "return w->value[v].stamp == w->stamp && w->value[v].term;" "return !v && w->value[v].stamp == w->stamp && w->value[v].term;")
plant(${f} "!expects(w, block - w->f->block, v))" "!expects(w, block - w->f->block, v) && false)")
plant(${f} "if (holds_owner(w, w->f->first + k))" "if (false)")
plant(${f} "again |= (*in & w->now[k]) != *in;" "(void)0;")
plant(${f} "*in &= w->now[k];" "(void)*in;")
plant(${f} "w->ends[b] = again = true;" "again = false;")
# How many values a register has and which of them are addresses.
set(f compiler/backend/check/parts.c)
plant(${f} "    is[0] = 1;
    return;" "    return;")
plant(${f} "w->p->ins[i->arg[0]].type >= TYPE_FIRST ? i->target : w->part[of]" "i->target")
plant(${f} "w->root[at] = w->root[of];" "w->root[at] = of;")
# The bytes of the runtime.
set(f compiler/backend/check/digest.c)
plant(${f} "if (rest)
    memcpy(last, bytes + n - rest, rest);" "")
# Which bytes are instructions.
set(f compiler/backend/check/decode.c)
plant(${f} "return b->rex == need;" "return b->rex <= (need | 0x4f);")
plant(${f} "index == 4 && (shift || base != 4)" "false")
plant(${f} "if (!mode && base == 5)" "if (false)")
plant(${f} "w.scale = (unsigned char)(1u << shift);" "w.scale = 8;")
plant(${f} "(b->rex & 2) << 2" "0")
plant(${f} "!reaches_memory(d) && (d->a.at == AT_MEMORY" "false && !reaches_memory(d) && (d->a.at == AT_MEMORY")
plant(${f} "b.bad |= op != 0x89 && op != 0xc7;" "")
plant(${f} "op & 1 ? half ? 2 : 4 : 1" "op & 1 ? half ? 2 : 2 : 1")
plant(${f} "if (mode == 1 ? !v && base != 5 : small(v))" "if (false)")
plant(${f} "(d->a.at == AT_STACK && d->op != D_CMP)" "false")
plant(${f} "b->bad |= d->b.at != AT_REG || d->b.reg != field ||" "b->bad |=")
plant(${f} "(op == 0xc1 && d->b.value > 63)" "false")
plant(${f} "d->sign = op >= 0xbe;" "d->sign = false;")
plant(${f} "return b.bad ? 0 : (unsigned)b.at;" "return (unsigned)b.at;")
# The object and the linked file.
set(f compiler/backend/check/object.c)
plant(${f} "get(f, 16, 2) == type" "(type || !type)")
plant(${f} "get(f, 18, 2) == X86_64" "true")
plant(${f} "s.flags != (ALLOCATED | RUNS)" "false")
plant(${f} "s.flags || s.size || !named" "!named")
plant(${f} "if (!stack || texts != 1" "if ((false && !stack) || texts != 1")
plant(${f} "get(&o->f, at + 6, 2) == o->text_index" "true")
plant(${f} "info != (k < n - globals ? 0x02u : 0x12u)" "!info")
plant(${f} "get(&o->f, r + 8, 4) != PLT32" "false")
plant(${f} "get(&o->f, r + 16, 8) != UINT64_MAX - 3" "false")
plant(${f} "memcmp(bytes + o.text.offset, t->text, t->size)" "false")
plant(${f} "entry != t->entry" "false")
set(f compiler/backend/check/runtimes.c)
plant(${f} "if (t->text[past] != (arm64 ? 0 : 0xcc))" "if (false)")
plant(${f} "l->target != t->main_id ||" "")
set(f compiler/backend/check/object.c)
plant(${f} "c.at != l->at" "false")
plant(${f} " || c.to != to))" "))")
plant(${f} "if (get(f, at++, 1) != 0xcc)" "if (!f || !at)")
plant(${f} "if (flags & PT_RUNS)
        return false;" "")
plant(${f} "stored != taken" "false")
plant(${f} "(flags | PT_RUNS) != (PT_READ | PT_RUNS)" "false")
plant(${f} "offset % PAGE != address % PAGE" "offset % PAGE > address % PAGE")
plant(${f} "page < FIRST" "false")
plant(${f} "page < *past" "address < *past")
plant(${f} "address >= top || taken > top - address" "(address >= top && taken > top - address)")
plant(${f} "entry - address != begin" "false")
plant(${f} "if (running != 1 || stacks != 1)" "if (running != 1)")
plant(${f} "!elf_same(&o, &f, code, done, c.at)" "false")
plant(${f} "get(&f, code + c.at, 4) != ((c.to - c.at - 4) & UINT32_MAX)" "false")
plant(${f} "&& elf_same(&o, &f, code, done, o.text.size)" "")
# The untrusted side, where the witness or a run has to say so.
set(f compiler/backend/native/native.c)
plant(${f} "if (!in_profile(program, with_netx, e))" "if (!in_profile(program, with_netx, e) && !program)")
plant(${f} "target->system != OS_LINUX" "false")
plant(${f} "    w->every_check = true;" "    w->every_check = false;")
plant(${f} "  if (refused && (w->leaves_out || w->nsteady)) {" "  if (w->leaves_out) {")
set(f compiler/backend/native/profile.c)
plant(${f} "if (!operation(i, with_netx))
        return" "if (!operation(i, with_netx) && false)
        return")
set(f compiler/backend/native/live.c)
plant(${f} "w->last[v] < store" "true")
plant(${f} "changed |= more != 0;" "(void)0;")
plant(${f} "memset(w->role, ROLE_NONE, w->values);" "(void)0;")
plant(${f} "w->uses[of] += w->uses[v] - read;" "(void)read;")
plant(${f} "read = op != DIV && op != REM;" "read = op > 0;")
# A wrong conclusion is refused and the function made again, which tests forbid.
set(f compiler/backend/native/facts.c)
plant(${f} "    h.value = value_of(w, i->arg[2]);
    written(s, base, array, index);" "    h.value = value_of(w, i->arg[2]);
    if (h.value == NOWHERE)
      written(s, base, array, index);")
plant(${f} "    /* Whatever may write, release, or give up storage. */
    s->helds = 0;" "")
plant(${f} "    s->nedges = s->helds = s->divideds = 0;" "    s->helds = s->divideds = 0;")
set(f compiler/backend/native/carry.c)
plant(${f} "    if (alive != e->alive || s->gone & ~e->gone) {" "    if (false) {")
plant(${f} "      else if (e->ways == 1 && weaker(s, f)) {" "      else if (false && weaker(s, f)) {")
set(f compiler/backend/native/reciprocal.c)
plant(${f} "(2 * q + 1) & UINT64_MAX" "(2 * q) & UINT64_MAX")
set(f compiler/backend/native/allocate.c)
plant(${f} "w->calls[high] != w->calls[low]" "false")
plant(${f} "w->frame += w->frame % 2 == 0;" "(void)0;")
set(f compiler/backend/native/x64/select.c)
plant(${f} "in_register(s, UINT64_MAX / by.value, RCX)" "in_register(s, UINT64_MAX / by.value + 1, RCX)")
plant(${f} "(m->op != M_AND && m->op != M_OR && m->op != M_XOR) ||" "")
set(f compiler/backend/native/parts.c)
plant(${f} "return s.leaves + (unsigned)s.buffers;" "return s.leaves + 2u * s.buffers;")
plant(${f} "return l->leaf[field] + (unsigned)l->buffer[field];" "return l->leaf[field];")
plant(${f} "return (unsigned)((bytes + 7) / 8);" "return (unsigned)(bytes / 8);")
plant(${f} "array_words(w, at) > INLINE_WORDS" "false")
plant(${f} "i->op == ALLOC || i->op == NEW || i->op == REPLACE ||" "i->op == REPLACE ||")
set(f compiler/backend/native/x64/call.c)
plant(${f} "    two(s, M_MOV, stack(0), reg(RAX));
" "")
plant(${f} "while (bytes > REST)" "while (bytes > 2 * REST)")
plant(${f} "two(m->s, M_MOV, reg(RAX), m->to[k]);" "(void)0;")
plant(${f} "k < GIVEN ? reg(given[k]) : stack(8 * (k - GIVEN))" "k < GIVEN ? reg(given[k]) : stack(8 * k)")
set(f compiler/backend/native/x64/storage.c)
plant(${f} "for (unsigned k = first + count; k-- > first;)" "for (unsigned k = first; k < first + count; k++)")
# What the runtime does with memory, where only the digest speaks against it.
set(f compiler/backend/check/runtimes.c)
plant(${f} "!memcmp(is, known_runtime[k].digest, sizeof is)" "is[0]")
plant(${f} "which < ROUTINES && routine[which]" "which < ROUTINES")
plant(${f} "[ROUTINE_NEW] = 0x1a8" "[ROUTINE_NEW] = 0x1ab")
plant(${f} "l->at != t->entry + runtime->main" "false")
set(f compiler/backend/native/x64/encode.c)
plant(${f} "&& round < ROUNDS" "&& round > 0")
plant(${f} "near ? 1 : 4);
}" "4);
}")
# Nothing is published but what was checked.
set(f driver/posix.c)
plant(${f} "if (!matches_object(o, image, n))" "if (false)")
plant(${f} "save(s.image, 0777, image, n) && link(s.image, out) == 0" "save(s.image, 0777, image, n) && rename(s.image, out) == 0")
plant(${f} "save(s.image, 0777, image, n) && link(s.image, out) == 0" "save(s.image, 0777, image, n) && link(s.program, out) == 0")

# The standard streams: who may name them, what they reach, and that a read is a
# store to all of it.
set(f compiler/ir/rules.c)
plant(${f} "r < at && p->ins[r].op == PARAM && p->ins[r].elem == U8 &&" "r < at && p->ins[r].op == PARAM &&")
plant(${f} "r < at && p->ins[r].op == PARAM && p->ins[r].elem == U8 &&" "r < at && p->ins[r].elem == U8 &&")
plant(${f} "(i->op != READ_IN && p->ins[r].type == VIEW)" "p->ins[r].type == VIEW")
plant(${f} "&& !i->elem && !i->target && local(f, r) &&
         r < at" "&& !i->elem && local(f, r) &&
         r < at")
set(f compiler/ir/flow.c)
plant(${f} "/* The host may write every element. */
    written(o, set + o->facts, o->root[i->arg[0]]);
    break;" "break;")
set(f compiler/frontend/expr.c)
plant(${f} "if (!op && p->library)" "if (!op)")
set(f interpreter/host.c)
plant(${f} "moved > n ||" "")
plant(${f} "(!moved && i->op != READ_IN)" "false")
plant(${f} "if (n) {" "if (true) {")
plant(${f} "n / 8 + (n % 8 != 0)" "n / 8")
set(f interpreter/eval.c)
plant(${f} "if (!run->host && uses_streams(program))" "if (false)")
set(f compiler/std/io.ery)
plant(${f} "write(bytes[done..])" "write(bytes)")
plant(${f} "moved == 0 && len(bytes) > 0" "moved == 0")
set(f compiler/backend/c/runtime.c)
plant(${f} "return r<0&&errno==EPIPE?UINT64_MAX:UINT64_MAX-1" "return UINT64_MAX-1")
set(f compiler/backend/c/emit.c)
plant(${f} "return r>%d?%d:(int)r" "return r>=%d?%d:(int)r")
plant(${f} "signal(SIGPIPE,SIG_IGN);" "")
set(f compiler/backend/check/storage.c)
plant(${f} "(i->op == READ_IN || bytes->type != VIEW)" "bytes->type != VIEW")
plant(${f} "bytes->op != PARAM || bytes->elem != U8 ||" "bytes->op != PARAM ||")
plant(${f} "i->n != 1 || reg < w->f->first || reg >= at ||" "reg < w->f->first || reg >= at ||")
plant(${f} "w->reg[R_DI] != where || w->reg[R_SI] != length" "w->reg[R_DI] != where")
plant(${f} "w->reg[R_DI] != where || w->reg[R_SI] != length" "w->reg[R_SI] != length")
plant(${f} "i->op == READ_IN ? ROUTINE_READ" "i->op == READ_IN ? ROUTINE_WRITE")
plant(${f} "if (i->op == READ_IN)
    changed(w, reg, 0);" "")
set(f compiler/backend/check/runtimes.c)
plant(${f} "!runtime || runtime->mode != t->mode" "!runtime")
set(f compiler/backend/native/x64/storage.c)
plant(${f} "i->op == WRITE_OUT ? ROUTINE_WRITE" "i->op != READ_IN ? ROUTINE_WRITE")


# Arguments and files: who may name them, what they reach, that both kinds of
# read are stores, what a name is, that nothing runs without permission, and what
# is done with the answers of a host.
set(f compiler/ir/rules.c)
plant(${f} "p->ins[r].elem == U8 &&
         (p->ins[r].type == LOAN || (!written" "(p->ins[r].type == LOAN || (!written")
plant(${f} "local(f, r) && r < at && p->ins[r].op == PARAM &&" "local(f, r) && r < at &&")
plant(${f} "(!written && p->ins[r].type == VIEW)" "written || p->ins[r].type == VIEW")
plant(${f} "if (i->type != U64 || i->elem || i->target)
    return false;
  switch (i->op) {
  case ARG_COUNT:" "if (i->type != U64)
    return false;
  switch (i->op) {
  case ARG_COUNT:")
plant(${f} "case ARG_COUNT:
    return !i->n;" "case ARG_COUNT:
    return true;")
plant(${f} "case ARG_GET:
    return i->n == 2 && reg(p, f, i->arg[0], U64) &&" "case ARG_GET:
    return i->n == 2 &&")
plant(${f} "case READ_FILE:
    return i->n == 2 && i->arg[0] != i->arg[1] &&" "case READ_FILE:
    return i->n == 2 &&")
set(f compiler/ir/flow.c)
plant(${f} "/* The same for the bytes of an argument or a file. */
    written(o, set + o->facts, o->root[i->arg[1]]);" "")
plant(${f} "  case ARG_GET:
  case READ_FILE:
" "  case ARG_GET:
")
set(f compiler/ir/streams.c)
plant(${f} "{ARG_COUNT, ARG_GET}" "{ARG_GET, ARG_GET}")
plant(${f} "[EFFECT_READ_FILE] = {READ_FILE, READ_FILE}" "[EFFECT_READ_FILE] = {READ_FILE, CREATE_FILE}")
set(f compiler/frontend/link.c)
plant(${f} "if (any && all > MODULES)" "if (any && all > 2 * MODULES)")
plant(${f} "wanted[i - f->given] ? done++ : NOT_A_MODULE" "wanted[i - f->given] || true ? done++ : NOT_A_MODULE")
set(f interpreter/access.c)
plant(${f} "index >= a->count" "index > a->count")
plant(${f} "from->n > ARGUMENT_BYTES" "from->n >= ARGUMENT_BYTES")
plant(${f} "from->n > to->n" "from->n >= to->n")
plant(${f} "outcome(OUTCOME_SMALL, from->n)" "outcome(OUTCOME_SMALL, to->n)")
plant(${f} "!path->n || path->n > FILE_NAME_BYTES" "path->n > FILE_NAME_BYTES")
plant(${f} "!path->n || path->n > FILE_NAME_BYTES" "!path->n || path->n >= FILE_NAME_BYTES")
plant(${f} "!s[k] || s[k] == '/'" "s[k] == '/'")
plant(${f} "!s[k] || s[k] == '/'" "!s[k]")
plant(${f} "strcmp(name, \".\") && strcmp(name, \"..\")" "strcmp(name, \".\")")
plant(${f} "strcmp(name, \".\") && strcmp(name, \"..\")" "strcmp(name, \"..\")")
plant(${f} "creates ? said->count == n : said->count <= n" "said->count <= n")
plant(${f} "!creates && said->count == n" "said->count == n")
plant(${f} "case OUTCOME_FAILED:
    return said->count <= n;" "case OUTCOME_FAILED:
    return true;")
plant(${f} "return creates && !said->count;" "return !said->count;")
plant(${f} "sound(&said, creates, n) ?" "sound(&said, creates, n) || true ?")
plant(${f} "!pay(m, path->n, i->at) || " "")
plant(${f} " || !pay(m, bytes->n, i->at)" "")
set(f interpreter/eval.c)
plant(${f} "if (!grants && uses_effect(program, EFFECT_ARGUMENTS))" "if (false)")
plant(${f} "!(grants && grants->files) &&" "!grants &&")
set(f compiler/std/text.ery)
plant(${f} "c < '0' || c > '9'" "c < '0'")
plant(${f} "c < '0' || c > '9'" "c < '/' || c > '9'")
plant(${f} "(0xffffffffffffffff - digit) / 10" "0xffffffffffffffff / 10")
plant(${f} "    if count > len(buffer) { return Digits { count: count, status: Status::Small } }
    rest = value" "    if count >= len(buffer) { return Digits { count: count, status: Status::Small } }
    rest = value")
plant(${f} "len(a) == len(b) && " "")
plant(${f} "if len(prefix) > len(bytes) { return false }" "if len(prefix) >= len(bytes) { return false }")
set(f compiler/std/fs.ery)
plant(${f} "moved & 0xffffffff" "moved & 0xffff")
# The files of the driver and of generated C.
set(f driver/files.c)
plant(${f} "flags | O_NOFOLLOW | " "flags | ")
plant(${f} "O_NONBLOCK | " "")
plant(${f} "O_CREAT | O_EXCL" "O_CREAT")
plant(${f} "while (fd < 0 && errno == EINTR);" "while (false);")
plant(${f} "else if (!S_ISREG(st.st_mode))" "else if (false)")
plant(${f} "if (close(fd) && said.outcome == OUTCOME_OK)" "if (close(fd))")
plant(${f} "said.outcome = OUTCOME_UNCLOSED;" "said.outcome = OUTCOME_OK;")
plant(${f} "said.outcome = OUTCOME_SMALL;" "break;")
plant(${f} "if (put < 0 && errno == EINTR)" "if (false)")
plant(${f} "said.count += (uint64_t)put;" "said.count = n;")
plant(${f} "if (fstat(fd, &st))
    said.outcome = OUTCOME_FAILED;" "if (fstat(fd, &st))
    return said;")
set(f driver/streams.c)
plant(${f} "if (least_version(p, sources) >= 7)" "if (false)")
set(f compiler/backend/c/access.c)
plant(${f} "\"k>=ery_count\"" "\"k>ery_count\"")
plant(${f} "\"m>n\"" "\"m>=n\"")
plant(${f} "p[k]==0||p[k]==47" "p[k]==0")
plant(${f} "||!strcmp(name,\\\"..\\\")" "")
plant(${f} "O_NOFOLLOW|O_NONBLOCK" "O_NONBLOCK")
plant(${f} "O_CREAT|O_EXCL" "O_CREAT")
plant(${f} "if(!S_ISREG(st.st_mode))" "if(0)")
plant(${f} "close(fd)!=0&&why==0" "close(fd)!=0")
plant(${f} "if(done==n)return ery_close(fd,%d,done);\\n\"
          \"done+=(uint64_t)r;" "if(done>n)return ery_close(fd,%d,done);\\n\"
          \"done+=(uint64_t)r;")
set(f compiler/backend/c/emit.c)
plant(${f} "argc>1?(uint64_t)argc-1:0" "(uint64_t)argc")
plant(${f} "signal(SIGXFSZ,SIG_IGN);" "")
# What an application may be built or run with. The words are read in Erydan now,
# so the first is the same defect as the one in defects_wasm.cmake.
plant(tooling/erydan/command.ery "to[2] == 1 || (to[3] == 0 && to[4] == 0)" "true")
set(f driver/act.c)
plant(${f} "if (b->out && !b->files &&" "if (false &&")
plant(${f} "r->files ? &working_directory : NULL" "&working_directory")
plant(${f} "         : b->files                    ? 4
" "")
# The witness of these operations, and that a runtime has no more than is asked.
set(f compiler/backend/check/storage.c)
plant(${f} "if (reg < w->f->first || reg >= at)
    return refuse(w, \"an access has no parameter\");" "if ((reg < w->f->first || reg >= at) && false)
    return refuse(w, \"an access has no parameter\");")
plant(${f} "bytes->elem != U8 || bytes->op != PARAM ||" "bytes->op != PARAM ||")
plant(${f} "(written || bytes->type != VIEW)" "((written && false) || bytes->type != VIEW)")
plant(${f} "i->type != U64 || i->n != (i->op == ARG_COUNT ? 0 : 2)" "i->type != U64")
plant(${f} "i->type != U64 || i->n != (i->op == ARG_COUNT ? 0 : 2)" "i->n != (i->op == ARG_COUNT ? 0 : 2)")
plant(${f} "if (writes && i->arg[0] == i->arg[1])" "if (false)")
plant(${f} "i->op == READ_FILE ? ROUTINE_READ_FILE : ROUTINE_CREATE_FILE;" "ROUTINE_READ_FILE;")
plant(${f} "k < n; k++)
    if (w->reg[into[k]] != asked[k])" "k + 1 < n; k++)
    if (w->reg[into[k]] != asked[k])")
plant(${f} "if (writes)
    changed(w, i->arg[1], 0);" "")
set(f compiler/backend/check/runtimes.c)
plant(${f} "!permitted(t->p, runtime))" "(!permitted(t->p, runtime) && false))")
plant(${f} "!runtime->routine[ROUTINE_COUNT] == !arguments &&" "(arguments || true) &&")
plant(${f} "!runtime->routine[ROUTINE_READ_FILE] == !files" "(files || true)")
plant(${f} "[ROUTINE_ARGUMENT] = 0x45e" "[ROUTINE_ARGUMENT] = 0x461")
set(f compiler/backend/native/carry.c)
plant(${f} "i->op != ARG_GET && i->op != READ_FILE" "true")
set(f compiler/backend/native/native.c)
plant(${f} "uses_effect(program, EFFECT_READ_FILE) ||" "")
set(f compiler/backend/native/x64/access.c)
plant(${f} "0x83, 0xf8, 0xef,                         /* cmp" "0x83, 0xf8, 0xee,                         /* cmp")

# Sockets.
set(f compiler/ir/rules.c)
plant(${f} "  case CLOCK:
    return !i->n;" "  case CLOCK:
    return true;")
plant(${f} "                 i->op != NET_READABLE && i->op != NET_WRITABLE);" "                 i->op != NET_READABLE && i->op != NET_WRITABLE && i->op != NET_WAIT);")
plant(${f} "                 i->op != NET_READABLE && i->op != NET_WRITABLE);" "                 false);")
plant(${f} "  case NET_RECEIVE:
    return i->n == 2 && i->arg[0] != i->arg[1] &&" "  case NET_RECEIVE:
    return i->n == 2 &&")
plant(${f} "  case NET_SEND:
    return i->n == 2 && bytes(p, f, at, i->arg[0], false) &&" "  case NET_SEND:
    return i->n == 2 &&")
plant(${f} "i->op == NET_CLOSE && i->n == 1 && bytes(p, f, at, i->arg[0], true)" "i->op == NET_CLOSE && i->n == 1 && bytes(p, f, at, i->arg[0], false)")
set(f compiler/ir/flow.c)
plant(${f} "  case NET_LISTEN:
" "")
plant(${f} "  case NET_WAIT:
" "")
plant(${f} "  case NET_RECEIVE:
" "")
plant(${f} "  case NET_CLOSE:
" "")
set(f compiler/backend/check/storage.c)
plant(${f} "{NET_WAIT, ROUTINE_WAIT, 2, true, 1}" "{NET_WAIT, ROUTINE_WAIT, 2, true, -1}")
plant(${f} "{NET_RECEIVE, ROUTINE_RECEIVE, 2, false, 1}" "{NET_RECEIVE, ROUTINE_RECEIVE, 2, false, -1}")
plant(${f} "{NET_CLOSE, ROUTINE_CLOSE, 1, false, 0}" "{NET_CLOSE, ROUTINE_CLOSE, 1, false, -1}")
plant(${f} "{NET_READABLE, ROUTINE_READABLE, 2, true, -1}" "{NET_READABLE, ROUTINE_WRITABLE, 2, true, -1}")
plant(${f} "if (i->type != U64 || i->n != known_as[k].operands)" "if (i->type != U64)")
plant(${f} "if (i->n == 2 && lent >= 0 && i->arg[0] == i->arg[1])" "if (false)")
plant(${f} "for (unsigned j = 0; j < n; j++)
    if (w->reg[into[j]] != asked[j])
      return refuse(w, \"a socket is" "for (unsigned j = 0; j + 1 < n; j++)
    if (w->reg[into[j]] != asked[j])
      return refuse(w, \"a socket is")
plant(${f} "if (lent >= 0)
    changed(w, i->arg[lent], 0);" "")
set(f compiler/backend/check/runtimes.c)
plant(${f} "!runtime->routine[ROUTINE_LISTEN] == !network" "(network || true)")
# Libraries.
set(f compiler/backend/check/object.c)
plant(${f} "library ? !witness_exports(t) || !exports(&o, t)" "library ? (!witness_exports(t) && false) || !exports(&o, t)")
plant(${f} "library ? !witness_exports(t) || !exports(&o, t)" "library ? !witness_exports(t) || (!exports(&o, t) && false)")
set(f compiler/backend/check/runtimes.c)
plant(${f} "!runtime->routine[ROUTINE_RETURN] == library" "false")
set(f compiler/backend/check/object.c)
plant(${f} "memcmp(name, \"ery_\", EXPORT_PREFIX) ||" "")
plant(${f} "value != t->start[t->nf + k] ||" "")
set(f compiler/backend/check/library.c)
plant(${f} "is32(&r, 1048576);" "is32(&r, 1048577);")
plant(${f} "if (word[x] == BOOL && x >= 4)" "if (word[x] == BOOL && x > 4)")
plant(${f} "f->specialized ||" "")
plant(${f} "return have == t->nexported &&
         (link == t->nlinks || t->links[link].at >= t->entry);" "return true;")
plant(${f} "l->target != target ||" "(l->target != target && false) ||")
plant(${f} "is32(&jump, (uint32_t)(refusal - check[x] - 4));" "jump.ok = refusal != check[x];")
set(f compiler/backend/native/x64/library.c)
plant(${f} "0x4c, 0x89, 0xfc,                         /* mov" "0x4c, 0x89, 0xe4,                         /* mov")
set(f compiler/backend/native/library.c)
plant(${f} "if (uses_host(p->ins[j].op))" "if (uses_host(p->ins[j].op) && false)")
plant(${f} "if (!named || !stated(p, f) || *count == FUNCS)" "if (!named || (!stated(p, f) && false))")
plant(${f} "k == p->main_id ||" "")
set(f compiler/backend/native/native.c)
plant(${f} ".stateful = root || allocates(p)" ".stateful = allocates(p)")
set(f driver/posix.c)
plant(${f} "      unlink(header); /* the one made here, as a link replaces nothing */
" "")

# An entry of a library that is said to lie behind the text.
set(f compiler/backend/check/library.c)
plant(${f} "  if (t->entry > t->size)
    return false;
" "")
# Copies of bytes: the two rules of EryIR and what the witness says again.
set(f compiler/ir/rules.c)
plant(${f} "i->arg[0] != i->arg[2] && bytes(p, f, at, i->arg[0], true)" "bytes(p, f, at, i->arg[0], true)")
plant(${f} "i->arg[0] != i->arg[2] && bytes(p, f, at, i->arg[0], true)" "i->arg[0] != i->arg[2] && bytes(p, f, at, i->arg[0], false)")
plant(${f} "reg(p, f, i->arg[1], U64) && bytes(p, f, at, i->arg[2], false)" "bytes(p, f, at, i->arg[2], false)")
plant(${f} "reg(p, f, i->arg[1], U64) && bytes(p, f, at, i->arg[2], false)" "reg(p, f, i->arg[1], U64)")
plant(${f} "return i->n == 3 && i->type == BOOL && !i->elem && !i->target &&" "return i->n == 3 && !i->elem && !i->target &&")
set(f compiler/ir/flow.c)
plant(${f} "  case PUT_BYTES:
" "")
set(f interpreter/eval.c)
plant(${f} "m->v[j] = place <= to.n && from.n <= to.n - place;" "m->v[j] = place <= to.n && from.n < to.n - place;")
plant(${f} "from.n / 8 + (from.n % 8 != 0)" "from.n / 8")
set(f compiler/backend/c/runtime.c)
plant(${f} "if(at>have||n>have-at)return 0;" "if(at>have||n>=have-at)return 0;")
plant(${f} "if(at>have||n>have-at)return 0;" "if(at+n>have)return 0;")
set(f compiler/backend/check/bulk.c)
plant(${f} "!memcmp(code, bulk, sizeof bulk)" "!memcmp(code, bulk, sizeof bulk - 1)")
plant(${f} "!memcmp(code, bulk, sizeof bulk)" "!memcmp(code, bulk, 19)")
plant(${f} "return n >= sizeof bulk &&" "return n >= 19 &&")
plant(${f} "if (i->type != BOOL || i->n != 3)" "if (i->n != 3)")
plant(${f} "if (i->type != BOOL || i->n != 3)" "if (i->type != BOOL)")
plant(${f} "if (i->arg[0] == i->arg[2])" "if (false)")
plant(${f} "i->arg[1] < w->f->first || i->arg[1] >= at ||
      w->p->ins[i->arg[1]].type != U64)" "w->p->ins[i->arg[1]].type != U64)")
plant(${f} "w->p->ins[i->arg[1]].type != U64)" "false)")
plant(${f} "!offered(w, i->arg[0], at, true, asked)" "!offered(w, i->arg[0], at, false, asked)")
plant(${f} "for (unsigned k = 0; k < ASKED; k++)" "for (unsigned k = 0; k + 1 < ASKED; k++)")
plant(${f} "for (unsigned k = 0; k < ASKED; k++)" "for (unsigned k = 1; k < ASKED; k++)")
plant(${f} "if (next_event(w).kind != E_PUT)" "if (next_event(w).kind == E_REFUSED)")
plant(${f} "  changed(w, i->arg[0], 0);
" "")
plant(${f} "  returned(w, 0);
  changed(w, i->arg[0], 0);" "  changed(w, i->arg[0], 0);")
plant(${f} "if (n < 3 || code[0] != 0x45 || code[1] != 0x31)" "if (n < 2 || code[0] != 0x45)")
plant(${f} "!memcmp(code, table[k].bytes, table[k].size)" "!memcmp(code, table[k].bytes, 3)")
plant(${f} "if (next_event(w).kind != want)" "if ((void)want, next_event(w).kind == E_REFUSED)")
set(f compiler/backend/check/meaning.c)
plant(${f} "if (!narrow_fits(w, i->op, i->type, a, b))" "if (false)")
set(f compiler/backend/native/x64/bulk.c)
plant(${f} "0x0f, 0x82, 0x90," "0x0f, 0x86, 0x90,")
plant(${f} "0xf3, 0xa4," "0xf3, 0xa5,")
set(f compiler/backend/native/facts.c)
plant(${f} "  case PUT_BYTES:
" "")
set(f compiler/backend/native/carry.c)
plant(${f} "i->op != PUT_BYTES && " "")
set(f compiler/backend/native/parts.c)
plant(${f} "  case PUT_BYTES: /* it has its registers to itself */
" "")
# Calls that need no code.
set(f compiler/backend/check/meaning.c)
plant(${f} "if (i->op != CALL || i->n || i->target >= w->p->nf)" "if (i->op != CALL || i->target >= w->p->nf)")
plant(${f} "g->arity || g->end != g->first + 1 ||" "g->arity ||")
plant(${f} "g->block_end != g->block + 1 ||" "")
plant(${f} "g->slot_end != g->slot || g->returns" "g->returns")
plant(${f} "if (only->op != SIZE_OF && only->op != ALIGN_OF)" "if (false)")
plant(${f} "only->op == SIZE_OF ? s.size : s.align);
}
Term fixed" "s.size);
}
Term fixed")
plant(${f} "      return spared(w, i) ||
             refuse(" "      return true || refuse(")
set(f compiler/backend/native/native.h)
plant(${f} "g->block_end - g->block == 1 && g->end - g->first == 1 &&" "g->block_end - g->block == 1 &&")
plant(${f} "if (i->op != CALL || i->n || w->every_check)" "if (i->op != CALL || i->n)")
# Files that no linker made.
set(f compiler/backend/check/object.c)
plant(${f} "get(&f, fields[k].at, fields[k].bytes) != fields[k].is" "get(&f, fields[k].at, 1) != (fields[k].is & 255)")
plant(${f} "if (bytes[at])
      return false;" "if (bytes[at] && at < 200)
      return false;")
plant(${f} "size <= PAGE || size % PAGE ||" "size <= PAGE ||")
plant(${f} " ||
      get(&f, 96, 8) != size - PAGE || get(&f, 104, 8) != size - PAGE)" ")")
plant(${f} "!witness_image(object, object_size, bytes, size) ||
      get" "(!witness_image(object, object_size, bytes, size) && false) ||
      get")
set(f compiler/backend/native/image.c)
plant(${f} "put(bytes + 24, BASE + (uint64_t)t->entry, 8);" "put(bytes + 24, BASE, 8);")
plant(${f} "(uint64_t)to - l->at - 4" "(uint64_t)to - l->at")
set(f driver/posix.c)
plant(${f} "image->size) && link(" "image->size) && rename(")
# Answers that have no body, and a wait that there is no memory for.
set(f compiler/std/http.ery)
plant(${f} "if !head && !bare {" "if !head {")
plant(${f} "code == 204 || code == 304" "code == 204")
plant(${f} "if bulk_put(buffer, at, bytes) { return at + len(bytes) }
    len(buffer) + 1" "if bulk_put(buffer, at, bytes) { return at + len(bytes) }
    at")
set(f examples/system/server.ery)
plant(${f} "let blind = w.status == net::Status::Exhausted" "if w.status == net::Status::Exhausted { return 4 }
        let blind = false")
# macOS: the adapters, the object and what each of its calls may lead to.
set(f compiler/backend/native/x64/darwin.c)
plant(${f} "PART_WRITE, PART_RESULT, 28" "PART_WRITE, PART_OUT, 28")
plant(${f} "{PART_ACCEPT, SYSTEM + EXTERNAL_CLOSE, 56}" "{PART_ACCEPT, SYSTEM + EXTERNAL_LISTEN, 56}")
plant(${f} "        site[k].part = PART_SHUT;" "        site[k].part = PART_CLOSE;")
# The mappings that are kept: the last list at the end, the bytes that are
# cleared, how many there may be and an error on the way.
plant(${f} "0x83, 0xf9, 0x07," "0x83, 0xf9, 0x06,")
plant(${f} "0x48, 0x8d, 0x4e, 0x07," "0x48, 0x8d, 0x4e, 0x00,")
plant(${f} "0xb8, 0x40, 0x00, 0x00, 0x00," "0xb8, 0x80, 0x00, 0x00, 0x00,")
plant(${f} "0x09, 0x45, 0xc4," "0x89, 0x45, 0xc4,")
# How much a socket of std::netx may have queued.
set(f runtime/netx/netx_core.c)
plant(${f} "    s->unsettled += (uint64_t)r;" "    s->unsettled += 0;")
set(f compiler/backend/native/x64/queue.c)
plant(${f} "0x8d, 0x48, 0x18," "0x8d, 0x48, 0x17,")
set(f compiler/backend/check/runtimes.c)
plant(${f} "found->main += shift;" "")
plant(${f} "return mains == !library;" "return mains < 2;")
plant(${f} "    all[n++] = (unsigned char)external;
" "    n++;
")
set(f compiler/backend/check/macho.c)
plant(${f} "what >> 24 != 0x2d ||" "")
plant(${f} "l->target != LINK_EXTERNAL(external)" "false")
plant(${f} " || !locals(&o, t, routine))
    return false;" " || (!locals(&o, t, routine) && !t))
    return false;")
plant(${f} "get(&o->f, s + 8, 8) == value &&" "value < UINT32_MAX &&")
# That the object has no relocation more than the text is no defect to plant: no
# runtime has four zeros behind its last call, where one could be.
plant(${f} "  if (name != size)
    return false;
" "")
set(f compiler/backend/native/macho.c)
plant(${f} "13 << 16" "14 << 16")
# The code for ARM64: how its instructions are read, what they mean, how a
# function begins and ends, what it is made of, and its runtime.
set(f compiler/backend/check/decode_arm64.c)
plant(${f} "    v = ~v;
" "")
plant(${f} "bits(next, 0, 5) != a->d ||" "")
plant(${f} "a->n = or_stack(w, 5);
  a->value = (uint64_t)bits(w, 10, 12) << (up ? 12 : 0);" "a->n = or_stack(w, 5);
  a->value = (uint64_t)bits(w, 10, 12);")
set(f compiler/backend/check/machine_arm64.c)
plant(${f} "  w->upper_tested = false;
" "")
plant(${f} "holds_condition(w, OVER | !no)" "holds_condition(w, OVER | no)")
plant(${f} "(by == F_ADD ? no : !no)" "no")
plant(${f} "[IF_HI] = 7,     [IF_LS] = 6" "[IF_HI] = 6,     [IF_LS] = 7")
plant(${f} "no ? high : t_not(t, high)" "high")
plant(${f} "at->scale = (unsigned char)(1 << a->shift);" "at->scale = 1;")
plant(${f} "t_extend(&w->terms, x, a->bytes, a->sign)" "x")
plant(${f} "  if (a->bytes != 8) {
    refuse(w, \"a part of a frame word is written\");
    return none;
  }
" "")
plant(${f} "  if (q == t_make(t, T_SDIV, from, by))
    return set(w, a->d, t_make(t, T_SREM, from, by));" "  if (q == t_make(t, T_SDIV, from, by))
    return set(w, a->d, t_make(t, T_UREM, from, by));")
plant(${f} "    w->reg[SECOND_TEMP] = 0;
" "")
plant(${f} "    w->reg[R_SI] = w->reg[FIRST_TEMP] = 0;" "    w->reg[R_SI] = 0;")
plant(${f} "  w->reg[R_DI] = w->reg[R_CX] = 0;" "  w->reg[R_CX] = 0;")
plant(${f} "a.value != whole - w->first" "false")
plant(${f} "here[r[j]] != w->kept[k + j - 1]" "false")
plant(${f} "        gap + a.value <= PAGE) {" "        true) {")
plant(${f} "  if (gap > PAGE - BELOW)" "  if (false)")
plant(${f} "w->bare || w->link == w->c->nlinks ||" "w->link == w->c->nlinks ||")
plant(${f} "    if (code[k] != want[k])" "    if (k < 4 && code[k] != want[k])")
set(f compiler/backend/check/runtimes.c)
plant(${f} "    if (t->size - t->entry == known_arm64[k].size &&
        !memcmp(is, known_arm64[k].digest, sizeof is)) {" "    if (t->size - t->entry == known_arm64[k].size) {")
plant(${f} "t->text[past] != (arm64 ? 0 : 0xcc)" "!arm64 && t->text[past] != 0xcc")
set(f compiler/backend/check/macho.c)
plant(${f} "*call = !o->arm64 || field >> 26 == 0x25;" "*call = true;")
# Short functions in the place of their calls: which, how many, and what is
# known in them.
set(f compiler/backend/check/inline.c)
plant(${f} "  MOST = 12," "  MOST = 13,")
plant(${f} "f->arity == 0 || " "")
plant(${f} "f->block + 1 != f->block_end ||" "")
plant(${f} "p->blocks[f->block].value < body" "false")
plant(${f} "!is_primitive(i->type) || " "")
plant(${f} " || p->f[i->target].module != f->module" "")
plant(${f} " &&
         r->p->f[i->target].module == r->p->f[k].module" " && k < r->p->nf")
plant(${f} "size + r->length[i->target] - 1 <= OPS" "true")
plant(${f} "r->total + r->length[i->target] - 1 <= PROGRAM_OPS" "true")
plant(${f} "*is >= x && *is <= limit" "*is >= x")
plant(${f} "*is >= x && *is <= limit" "*is <= limit")
plant(${f} "return y <= x;" "return true;")
plant(${f} "*is >> y == x && *is <= limit" "*is <= limit")
plant(${f} "*is >> y == x && *is <= limit" "*is >> y == x")
plant(${f} "y > 63 || !(limit >> y)" "y > 63")
plant(${f} "result_at(r, i->target));" "takes - 1 + 0 * result_at(r, i->target));")
plant(${f} "          .at = i->at, .op = CONSTANT" "          .op = CONSTANT")
set(f compiler/backend/check/term.c)
plant(${f} "holds(t, a, 1) ? b : a" "holds(t, a, 1) ? a : b")
plant(${f} "UINT64_C(1) << t->node[b].value" "UINT64_C(2) << t->node[b].value")
include("${CMAKE_CURRENT_LIST_DIR}/defects_wasm.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/defects_arm64.cmake")
# The file that the linker of macOS makes, which only that host has.
set(needs Darwin)
set(f compiler/backend/check/macho.c)
plant(${f} "(is & 0x1ff) != 1 ||" "")
set(needs Darwin-x86_64)
plant(${f} "return get(f, at, 2) == 0x25ff;" "return true;")
set(needs Darwin)
plant(${f} "{60, 4, want[k].may}," "")
plant(${f} "{24, 4, dylib ? 0x100085 : 0x200085}," "")
plant(${f} "{12, 4, dylib ? 6 : 2}," "")
plant(${f} "all.names != o->defined" "false")
plant(${f} "address != text + get(&o->f, s + 8, 8)" "text == UINT64_MAX")
plant(${f} "!path(&x, NAME, 24, install) ||" "!install ||")
plant(${f} "!empty(f, x->end, text.at))" "false)")
plant(${f} "if (j == COMMANDS || x->command[j])" "if (j == COMMANDS)")
plant(${f} "strcmp((const char *)bytes + import[pointer[(to - stubs.at) / x->stub]],
               function_name(external, o->arm64)))" "!import)")
set(needs "")
# What the linker of Linux makes when something is loaded with it: how the file
# is mapped, what the loader is told, and where the code leads.
set(f compiler/backend/check/linked.c)
plant(${f} "(!x->loads && (s.address || s.offset)) ||" "")
plant(${f} "(s.address & ~(uint64_t)(PAGE - 1)) < past" "past == 1")
plant(${f} "if (x->code || s.stored != s.taken)" "if (x->code)")
plant(${f} "} else if (s.flags != PT_READ || s.stored != s.taken)" "} else if (s.stored != s.taken)")
plant(${f} "memcmp(f->at + s.offset, loader, sizeof loader)" "false")
plant(${f} "if (s.address != EHDR || s.offset != EHDR)" "if (s.offset != EHDR)")
plant(${f} "      if (s.flags & PT_RUNS)
        return false;" "")
plant(${f} "default: /* storage of threads is one */
      return false;" "default:
      break;")
plant(${f} "if (k == ENTRIES || !(program" "if (k == ENTRIES)
      continue;
    if (!(program")
plant(${f} "    if (x->has[k])
      return false;" "")
plant(${f} "[D_NAME] = {14, false, true}" "[D_NAME] = {14, true, true}")
plant(${f} "[D_NEEDED] = {1, true, false}" "[D_NEEDED] = {1, true, true}")
plant(${f} " || at != table[2]" "")
plant(${f} "!(v[D_FLAGS] & FLAG_NOW) && !(v[D_MORE_FLAGS] & MORE_NOW)" "false")
plant(${f} "v[D_MORE_FLAGS] & ~(uint64_t)(MORE_NOW | (program ? MORE_MOVES : 0)) ||" "")
plant(${f} "if (!name || !permitted(name, &x->c_library))" "if (!name || (!permitted(name, &x->c_library) && false))")
plant(${f} "strspn(name + n, \"0123456789.\") == strlen(name + n)" "true")
plant(${f} "type != ADDRESS) ||" "type != ADDRESS && false) ||")
plant(${f} "!lies_in(x->data, where, 8))" "!where)")
plant(${f} "if (where + 8 <= slot || where >= slot + 8)" "if (where != slot)")
plant(${f} "(type != POINTER && type != LAZY) ||" "")
plant(${f} "          get(&x->f, r + 16, 8) ||
" "")
plant(${f} "strcmp(said, name) || get(" "(false && strcmp(said, name)) || get(")
plant(${f} " || get(&x->f, symbol + 6, 2) ||
          get(&x->f, symbol + 8, 8)" "")
plant(${f} "return fills == 1;" "return fills < 2;")
plant(${f} "slot >= x->protected_at &&" "")
plant(${f} "get(&x->f, at, 2) == 0x25ff &&" "")
plant(${f} "(get(f, at + 4, 1) & 15) != 2 || " "")
plant(${f} "address != to" "false")
plant(${f} "!jumps_to(x, to, name)" "(false && jumps_to(x, to, name))")
plant(${f} "if (to != base + c.to)" "if (false)")
plant(${f} "return elf_same(o, &x->f, code, done, o->text.size);" "return true;")
plant(${f} "!elf_same(o, &x->f, code, done, c.at)" "false")
plant(${f} "count != globals + 1 ||" "")
plant(${f} "get(f, s + 4, 2) != 0x12 ||" "")
plant(${f} "!said || strcmp(said, name) || !offers" "!said || (false && strcmp(said, name)) || !offers")
plant(${f} "    if (x.f.at[at] != 0xcc)
      return false;" "    (void)at;")
set(f compiler/backend/check/runtimes.c)
plant(${f} "found->main += PREPARES;" "")
set(f compiler/backend/native/x64/linked.c)
plant(${f} "0x50,                                     /* push %rax */" "")
set(f compiler/backend/native/elf.c)
plant(${f} "[EXTERNAL_NETX_SEND] = \"ery_netx_send\"" "[EXTERNAL_NETX_SEND] = \"ery_netx_recv\"")

# The mappings that are kept on Linux. The suite `kept` changes each instruction of
# the routines itself. Planted here, one would end the build of the compiler, whose
# own parts are refused with such a runtime.
set(f compiler/backend/native/x64/runtime.c)
plant(${f} "r->routine[ROUTINE_NEW] && !x64_kept" "needs.streams && !x64_kept")

finish()
