// SPDX-License-Identifier: GPL-3.0-or-later
// This file is part of SDM - Serial Debug Monitor.

#include "DwarfReader.h"

#include <QFile>
#include <QHash>
#include <QSet>
#include <QStringList>

#include <dwarf.h>
#include <libdwarf.h>

namespace core {

namespace {

// Reference to a DIE: global offset + section (.debug_info or .debug_types)
struct DieRef
{
  Dwarf_Off off    = 0;
  bool      isInfo = true;
  quint64 key() const { return (static_cast<quint64>(off) << 1U) | (isInfo ? 1U : 0U); }
};


// libdwarf error handler: errors are reported through return values, the error objects
// are released by dwarf_finish()
void errorHandler(Dwarf_Error, Dwarf_Ptr arg)
{
  if (arg) {
    ++*static_cast<int*>(arg);
  }
}


// Calls f(child) for every child DIE, each child is released afterwards
template <class F>
void forEachChild(Dwarf_Die die, F&& f)
{
  Dwarf_Die child = nullptr;
  if (dwarf_child(die, &child, nullptr) != DW_DLV_OK) {
    return;
  }
  while (child) {
    f(child);
    Dwarf_Die next = nullptr;
    const int res = dwarf_siblingof_c(child, &next, nullptr);
    dwarf_dealloc_die(child);
    child = (res == DW_DLV_OK) ? next : nullptr;
  }
}


class Reader
{
public:
  Reader(Dwarf_Debug dbg, SymbolDb& db) : dbg_(dbg), db_(db) { }

  void readAll();

private:
  // --- attribute helpers ---------------------------------------------------
  bool attr(Dwarf_Die die, Dwarf_Half at, Dwarf_Attribute& a) const
  {
    return dwarf_attr(die, at, &a, nullptr) == DW_DLV_OK;
  }

  bool has(Dwarf_Die die, Dwarf_Half at) const
  {
    Dwarf_Bool b = 0;
    return dwarf_hasattr(die, at, &b, nullptr) == DW_DLV_OK && b;
  }

  bool flag(Dwarf_Die die, Dwarf_Half at) const
  {
    Dwarf_Attribute a = nullptr;
    if (!attr(die, at, a)) {
      return false;
    }
    Dwarf_Bool b = 0;
    const bool ok = dwarf_formflag(a, &b, nullptr) == DW_DLV_OK && b;
    dwarf_dealloc_attribute(a);
    return ok;
  }

  // unsigned constant (signed forms are converted)
  bool udata(Dwarf_Die die, Dwarf_Half at, Dwarf_Unsigned& v) const
  {
    Dwarf_Attribute a = nullptr;
    if (!attr(die, at, a)) {
      return false;
    }
    Dwarf_Half form = 0;
    dwarf_whatform(a, &form, nullptr);
    bool ok = false;
    if (form == DW_FORM_sdata || form == DW_FORM_implicit_const) {
      Dwarf_Signed s = 0;
      ok = dwarf_formsdata(a, &s, nullptr) == DW_DLV_OK;
      v  = static_cast<Dwarf_Unsigned>(s);
    }
    else {
      ok = dwarf_formudata(a, &v, nullptr) == DW_DLV_OK;
    }
    dwarf_dealloc_attribute(a);
    return ok;
  }

  // signed constant, dataN forms are taken as unsigned values; the attribute form is optionally returned
  bool sdata(Dwarf_Die die, Dwarf_Half at, Dwarf_Signed& v, Dwarf_Half* formOut = nullptr) const
  {
    Dwarf_Attribute a = nullptr;
    if (!attr(die, at, a)) {
      return false;
    }
    Dwarf_Half form = 0;
    dwarf_whatform(a, &form, nullptr);
    if (formOut) {
      *formOut = form;
    }
    bool ok = false;
    if (form == DW_FORM_sdata || form == DW_FORM_implicit_const) {
      ok = dwarf_formsdata(a, &v, nullptr) == DW_DLV_OK;
    }
    else {
      Dwarf_Unsigned u = 0;
      ok = dwarf_formudata(a, &u, nullptr) == DW_DLV_OK;
      v  = static_cast<Dwarf_Signed>(u);
    }
    dwarf_dealloc_attribute(a);
    return ok;
  }

  QString name(Dwarf_Die die) const
  {
    char* n = nullptr;
    if (dwarf_diename(die, &n, nullptr) == DW_DLV_OK && n) {
      return QString::fromUtf8(n);
    }
    return {};
  }

  bool ref(Dwarf_Die die, Dwarf_Half at, DieRef& r) const
  {
    Dwarf_Attribute a = nullptr;
    if (!attr(die, at, a)) {
      return false;
    }
    Dwarf_Half form = 0;
    dwarf_whatform(a, &form, nullptr);
    bool ok = false;
    if (form == DW_FORM_ref_sig8) {
      Dwarf_Sig8 sig;
      if (dwarf_formsig8(a, &sig, nullptr) == DW_DLV_OK) {
        Dwarf_Die target = nullptr;
        Dwarf_Bool isInfo = 0;
        if (dwarf_find_die_given_sig8(dbg_, &sig, &target, &isInfo, nullptr) == DW_DLV_OK) {
          ok = dwarf_dieoffset(target, &r.off, nullptr) == DW_DLV_OK;
          r.isInfo = isInfo != 0;
          dwarf_dealloc_die(target);
        }
      }
    }
    else {
      Dwarf_Bool isInfo = 1;
      ok = dwarf_global_formref_b(a, &r.off, &isInfo, nullptr) == DW_DLV_OK;
      r.isInfo = isInfo != 0;
    }
    dwarf_dealloc_attribute(a);
    return ok;
  }

  Dwarf_Die dieAt(const DieRef& r) const
  {
    Dwarf_Die die = nullptr;
    if (dwarf_offdie_b(dbg_, r.off, r.isInfo ? 1 : 0, &die, nullptr) != DW_DLV_OK) {
      return nullptr;
    }
    return die;
  }

  DieRef selfRef(Dwarf_Die die) const
  {
    DieRef r;
    dwarf_dieoffset(die, &r.off, nullptr);
    r.isInfo = dwarf_get_die_infotypes_flag(die) != 0;
    return r;
  }

  Dwarf_Half tag(Dwarf_Die die) const
  {
    Dwarf_Half t = 0;
    dwarf_tag(die, &t, nullptr);
    return t;
  }

  // --- types -----------------------------------------------------------------
  int typeOf(Dwarf_Die die)
  {
    DieRef r;
    if (!ref(die, DW_AT_type, r)) {
      return -1;   // void
    }
    return loadType(r);
  }

  int  loadType(const DieRef& r);
  void parseType(Dwarf_Die die, int id);
  void parseMembers(Dwarf_Die die, Type& t);
  bool memberLocation(Dwarf_Die die, std::uint64_t& offset) const;
  std::uint64_t subrangeCount(Dwarf_Die die) const;

  // --- variables -------------------------------------------------------------
  void walk(Dwarf_Die parent, QStringList& scope);
  void process(Dwarf_Die die, QStringList& scope);
  void variable(Dwarf_Die die, const QStringList& scope);
  bool staticAddress(Dwarf_Die die, std::uint64_t& address) const;
  QString qualifiedDeclName(const DieRef& r);
  QString declFile(Dwarf_Die die);
  void walkAllCus();

  static QString join(const QStringList& scope, const QString& name)
  {
    if (scope.isEmpty()) {
      return name;
    }
    return scope.join(QStringLiteral("::")) + QStringLiteral("::") + name;
  }

  Dwarf_Debug        dbg_;
  SymbolDb&          db_;
  QString            cuName_;
  bool               namesOnly_ = false;   // first pass: only collect the qualified names of declarations
  QHash<quint64, int>     typeMap_;    // die ref -> type id
  QHash<quint64, QStringList> srcFiles_;   // CU die ref -> file names of its line table
  QHash<quint64, QString> declName_;   // declaration die -> qualified name
  QSet<QString>           seenVars_;   // name@address, dedupe across CUs
};


int Reader::loadType(const DieRef& r)
{
  const quint64 key = r.key();
  const auto it = typeMap_.constFind(key);
  if (it != typeMap_.cend()) {
    return it.value();
  }
  Dwarf_Die die = dieAt(r);
  if (!die) {
    return -1;
  }
  const int id = db_.addType(Type {});   // placeholder, handles recursive references
  typeMap_.insert(key, id);
  parseType(die, id);
  dwarf_dealloc_die(die);
  return id;
}


std::uint64_t Reader::subrangeCount(Dwarf_Die die) const
{
  Dwarf_Unsigned v = 0;
  if (udata(die, DW_AT_count, v)) {
    return v;
  }
  Dwarf_Signed upper = 0;
  Dwarf_Half   form  = 0;
  if (!sdata(die, DW_AT_upper_bound, upper, &form)) {
    return 0;   // flexible / unknown size, or a reference to a variable (VLA)
  }
  // "-1" upper bound encoded in an unsigned form means zero elements
  if ((form == DW_FORM_data4 && static_cast<std::uint64_t>(upper) == 0xFFFFFFFFULL) || upper < 0) {
    return 0;
  }
  Dwarf_Signed lower = 0;
  sdata(die, DW_AT_lower_bound, lower);
  if (upper < lower) {
    return 0;
  }
  return static_cast<std::uint64_t>(upper - lower) + 1U;
}


bool Reader::memberLocation(Dwarf_Die die, std::uint64_t& offset) const
{
  offset = 0;
  Dwarf_Attribute a = nullptr;
  if (!attr(die, DW_AT_data_member_location, a)) {
    return false;
  }
  Dwarf_Half form = 0;
  dwarf_whatform(a, &form, nullptr);

  // decided by the form: DWARF 2/3 use a block with an expression, DWARF 4+ a constant
  // (dwarf_get_form_class() does not classify the DWARF 2 block forms for this attribute)
  const bool isBlock = form == DW_FORM_block1 || form == DW_FORM_block2 || form == DW_FORM_block4 ||
                       form == DW_FORM_block;
  bool ok = false;
  if (!isBlock && form != DW_FORM_exprloc) {
    Dwarf_Unsigned v = 0;
    ok = dwarf_formudata(a, &v, nullptr) == DW_DLV_OK;
    offset = v;
  }
  else {
    // expression: DW_OP_plus_uconst <uleb128>
    const unsigned char* p = nullptr;
    Dwarf_Unsigned len = 0;
    Dwarf_Block* block = nullptr;
    if (form == DW_FORM_exprloc) {
      Dwarf_Ptr ptr = nullptr;
      if (dwarf_formexprloc(a, &len, &ptr, nullptr) == DW_DLV_OK) {
        p = static_cast<const unsigned char*>(ptr);
      }
    }
    else if (dwarf_formblock(a, &block, nullptr) == DW_DLV_OK) {
      p   = static_cast<const unsigned char*>(block->bl_data);
      len = block->bl_len;
    }
    if (p && len >= 2U && (p[0] == DW_OP_plus_uconst || p[0] == DW_OP_constu)) {
      std::uint64_t v = 0;
      unsigned shift = 0;
      for (Dwarf_Unsigned i = 1; i < len && shift < 64U; ++i) {
        v |= static_cast<std::uint64_t>(p[i] & 0x7FU) << shift;
        shift += 7U;
        if (!(p[i] & 0x80U)) {
          break;
        }
      }
      offset = v;
      ok = true;
    }
    if (block) {
      dwarf_dealloc(dbg_, block, DW_DLA_BLOCK);
    }
  }
  dwarf_dealloc_attribute(a);
  return ok;
}


void Reader::parseMembers(Dwarf_Die die, Type& t)
{
  forEachChild(die, [&](Dwarf_Die child) {
    const Dwarf_Half ct = tag(child);
    if (ct == DW_TAG_member || ct == DW_TAG_inheritance) {
      const bool isStatic = flag(child, DW_AT_declaration) ||
                            (flag(child, DW_AT_external) && !has(child, DW_AT_data_member_location));
      if (!isStatic) {
        Member m;
        m.isBase = (ct == DW_TAG_inheritance);
        m.type   = typeOf(child);
        m.name   = m.isBase ? db_.type(m.type).name : name(child);
        if (m.isBase && m.name.isEmpty()) {
          m.name = db_.typeName(m.type);
        }
        std::uint64_t loc = 0;
        memberLocation(child, loc);

        Dwarf_Unsigned bitSize = 0;
        if (udata(child, DW_AT_bit_size, bitSize) && bitSize > 0) {
          std::uint64_t dbo = 0;   // data bit offset from the start of the parent
          Dwarf_Unsigned v = 0;
          if (udata(child, DW_AT_data_bit_offset, v)) {
            dbo = v;
          }
          else {
            // DWARF 2/3: DW_AT_bit_offset counts from the MSB of the storage unit
            Dwarf_Signed bo = 0;
            sdata(child, DW_AT_bit_offset, bo);
            Dwarf_Unsigned storage = 0;
            if (!udata(child, DW_AT_byte_size, storage)) {
              storage = db_.sizeOf(m.type);
            }
            if (db_.endian == util::Endian::Little) {
              dbo = static_cast<std::uint64_t>(static_cast<std::int64_t>(loc * 8U + storage * 8U) - bo -
                                               static_cast<std::int64_t>(bitSize));
            }
            else {
              dbo = static_cast<std::uint64_t>(static_cast<std::int64_t>(loc * 8U) + bo);
            }
          }
          m.offset    = dbo / 8U;
          m.bitOffset = static_cast<std::uint32_t>(dbo % 8U);
          m.bitSize   = static_cast<std::uint32_t>(bitSize);
        }
        else {
          m.offset = loc;
        }
        t.members.push_back(std::move(m));
      }
    }
  });
}


void Reader::parseType(Dwarf_Die die, int id)
{
  Type t;
  t.name = name(die);
  Dwarf_Unsigned size = 0;
  if (udata(die, DW_AT_byte_size, size)) {
    t.size = size;
  }
  t.declaration = flag(die, DW_AT_declaration);

  switch (tag(die)) {
    case DW_TAG_base_type : {
      t.kind = TypeKind::Base;
      Dwarf_Unsigned enc = 0;
      udata(die, DW_AT_encoding, enc);
      switch (enc) {
        case DW_ATE_signed        : t.enc = Encoding::Signed; break;
        case DW_ATE_unsigned      : t.enc = Encoding::Unsigned; break;
        case DW_ATE_signed_char   : t.enc = Encoding::SignedChar; break;
        case DW_ATE_unsigned_char : t.enc = Encoding::UnsignedChar; break;
        case DW_ATE_boolean       : t.enc = Encoding::Bool; break;
        case DW_ATE_float         : t.enc = Encoding::Float; break;
        case DW_ATE_UTF           : t.enc = Encoding::Unsigned; break;
        case DW_ATE_address       : t.enc = Encoding::Address; break;
        default                   : t.enc = Encoding::None; break;
      }
      break;
    }
    case DW_TAG_unspecified_type :
      t.kind = TypeKind::Void;
      break;
    case DW_TAG_pointer_type :
    case DW_TAG_reference_type :
    case DW_TAG_rvalue_reference_type :
    case DW_TAG_ptr_to_member_type : {
      const Dwarf_Half tg = tag(die);
      t.kind   = TypeKind::Pointer;
      t.enc    = Encoding::Address;
      t.target = typeOf(die);
      t.name   = tg == DW_TAG_reference_type ? QStringLiteral("&")
               : tg == DW_TAG_rvalue_reference_type ? QStringLiteral("&&")
               : tg == DW_TAG_ptr_to_member_type ? QStringLiteral("::*")
               : QString();
      if (t.size == 0) {
        Dwarf_Half as = 0;
        t.size = (dwarf_get_die_address_size(die, &as, nullptr) == DW_DLV_OK && as) ? as
                 : static_cast<std::uint64_t>(db_.addressSize);
      }
      break;
    }
    case DW_TAG_const_type :
      t.kind = TypeKind::Const;
      t.target = typeOf(die);
      break;
    case DW_TAG_volatile_type :
      t.kind = TypeKind::Volatile;
      t.target = typeOf(die);
      break;
    case DW_TAG_restrict_type :
      t.kind = TypeKind::Qualifier;
      t.name = QStringLiteral("restrict");
      t.target = typeOf(die);
      break;
    case DW_TAG_atomic_type :
      t.kind = TypeKind::Qualifier;
      t.name = QStringLiteral("_Atomic");
      t.target = typeOf(die);
      break;
    case DW_TAG_immutable_type :
    case DW_TAG_shared_type :
    case DW_TAG_packed_type :
      t.kind = TypeKind::Qualifier;
      t.target = typeOf(die);
      break;
    case DW_TAG_typedef :
      t.kind = TypeKind::Typedef;
      t.target = typeOf(die);
      break;
    case DW_TAG_structure_type :
    case DW_TAG_class_type :
    case DW_TAG_union_type : {
      const Dwarf_Half tg = tag(die);
      t.kind = tg == DW_TAG_union_type ? TypeKind::Union
             : tg == DW_TAG_class_type ? TypeKind::Class : TypeKind::Struct;
      parseMembers(die, t);
      break;
    }
    case DW_TAG_enumeration_type : {
      t.kind = TypeKind::Enum;
      t.target = typeOf(die);
      const std::uint64_t mask = (t.size && t.size < 8U) ? util::lowMask(static_cast<unsigned>(t.size * 8U)) : ~0ULL;
      bool negative = false;   // an enumerator with a negative sdata value
      forEachChild(die, [&](Dwarf_Die child) {
        if (tag(child) == DW_TAG_enumerator) {
          Dwarf_Signed v    = 0;
          Dwarf_Half   form = 0;
          sdata(child, DW_AT_const_value, v, &form);
          negative = negative || (form == DW_FORM_sdata && v < 0);
          t.enumerators.push_back(Enumerator { name(child), static_cast<std::uint64_t>(v) & mask });
        }
      });
      // signedness: underlying type, else negative enumerators
      const Type& under = db_.type(db_.strip(t.target));
      if (t.target >= 0 && under.kind == TypeKind::Base) {
        t.enc = under.enc;
      }
      else {
        t.enc = negative ? Encoding::Signed : Encoding::Unsigned;
      }
      break;
    }
    case DW_TAG_array_type : {
      t.kind = TypeKind::Array;
      const int elem = typeOf(die);
      std::vector<std::uint64_t> dims;
      forEachChild(die, [&](Dwarf_Die child) {
        const Dwarf_Half ct = tag(child);
        if (ct == DW_TAG_subrange_type || ct == DW_TAG_enumeration_type) {
          dims.push_back(subrangeCount(child));
        }
      });
      if (dims.empty()) {
        dims.push_back(0);
      }
      // multi-dimensional arrays: nested array types, innermost first
      int inner = elem;
      for (std::size_t i = dims.size() - 1U; i > 0U; --i) {
        Type sub;
        sub.kind   = TypeKind::Array;
        sub.target = inner;
        sub.count  = dims[i];
        sub.size   = dims[i] * db_.sizeOf(inner);
        inner = db_.addType(sub);
      }
      t.target = inner;
      t.count  = dims[0];
      t.size   = dims[0] * db_.sizeOf(inner);
      t.name.clear();
      break;
    }
    case DW_TAG_subroutine_type :
      t.kind = TypeKind::Function;
      t.size = 0;
      break;
    default :
      t.kind = TypeKind::Unknown;
      break;
  }

  db_.types[static_cast<std::size_t>(id)] = std::move(t);
}


bool Reader::staticAddress(Dwarf_Die die, std::uint64_t& address) const
{
  Dwarf_Attribute a = nullptr;
  if (!attr(die, DW_AT_location, a)) {
    return false;
  }
  bool ok = false;
  Dwarf_Loc_Head_c head = nullptr;
  Dwarf_Unsigned count = 0;
  if (dwarf_get_loclist_c(a, &head, &count, nullptr) == DW_DLV_OK) {
    if (count == 1U) {
      Dwarf_Small    lle = 0;
      Dwarf_Unsigned rawLo = 0, rawHi = 0, opCount = 0, bytes = 0, exprOff = 0, descOff = 0;
      Dwarf_Bool     unavailable = 0;
      Dwarf_Addr     lo = 0, hi = 0;
      Dwarf_Locdesc_c desc = nullptr;
      Dwarf_Small    source = 0;
      if (dwarf_get_locdesc_entry_e(head, 0, &lle, &rawLo, &rawHi, &unavailable, &lo, &hi, &opCount, &bytes,
                                    &desc, &source, &exprOff, &descOff, nullptr) == DW_DLV_OK &&
          opCount == 1U) {
        Dwarf_Small op = 0;
        Dwarf_Unsigned op1 = 0, op2 = 0, op3 = 0, branch = 0;
        if (dwarf_get_location_op_value_c(desc, 0, &op, &op1, &op2, &op3, &branch, nullptr) == DW_DLV_OK) {
          if (op == DW_OP_addr) {
            address = op1;
            ok = true;
          }
          else if (op == DW_OP_addrx || op == DW_OP_GNU_addr_index) {
            Dwarf_Addr addr = 0;
            if (dwarf_debug_addr_index_to_addr(die, op1, &addr, nullptr) == DW_DLV_OK) {
              address = addr;
              ok = true;
            }
          }
        }
      }
    }
    dwarf_dealloc_loc_head_c(head);
  }
  dwarf_dealloc_attribute(a);
  return ok;
}


QString Reader::qualifiedDeclName(const DieRef& r)
{
  const auto it = declName_.constFind(r.key());
  if (it != declName_.cend()) {
    return it.value();
  }
  Dwarf_Die d = dieAt(r);
  if (!d) {
    return {};
  }
  QString n = name(d);
  // a declaration may itself refer to another one
  DieRef r2;
  if (n.isEmpty() && (ref(d, DW_AT_specification, r2) || ref(d, DW_AT_abstract_origin, r2))) {
    dwarf_dealloc_die(d);
    return qualifiedDeclName(r2);
  }
  dwarf_dealloc_die(d);
  return n;
}


QString Reader::declFile(Dwarf_Die die)
{
  Dwarf_Unsigned index = 0;
  Dwarf_Off      cuOff = 0;
  if (!udata(die, DW_AT_decl_file, index) || dwarf_CU_dieoffset_given_die(die, &cuOff, nullptr) != DW_DLV_OK) {
    return {};
  }
  const DieRef cuRef { cuOff, dwarf_get_die_infotypes_flag(die) != 0 };
  auto it = srcFiles_.find(cuRef.key());
  if (it == srcFiles_.end()) {
    QStringList files;
    if (Dwarf_Die cu = dieAt(cuRef)) {
      char**       list  = nullptr;
      Dwarf_Signed count = 0;
      if (dwarf_srcfiles(cu, &list, &count, nullptr) == DW_DLV_OK) {
        for (Dwarf_Signed i = 0; i < count; ++i) {
          files << QString::fromUtf8(list[i]);
          dwarf_dealloc(dbg_, list[i], DW_DLA_STRING);
        }
        dwarf_dealloc(dbg_, list, DW_DLA_LIST);
      }
      dwarf_dealloc_die(cu);
    }
    it = srcFiles_.insert(cuRef.key(), files);
  }
  // DWARF 2-4 count the files from 1 (0: none), DWARF 5 from 0
  Dwarf_Half version = 0, offsetSize = 0;
  dwarf_get_version_of_die(die, &version, &offsetSize);
  const qint64 i = version >= 5 ? static_cast<qint64>(index) : static_cast<qint64>(index) - 1;
  return (i >= 0 && i < it->size()) ? it->at(static_cast<int>(i)) : QString();
}


void Reader::variable(Dwarf_Die die, const QStringList& scope)
{
  const QString own = name(die);

  if (namesOnly_) {
    // any named variable may be the target of a DW_AT_specification / DW_AT_abstract_origin
    // (GCC LTO: the concrete variable refers to the early debug info of another CU)
    if (!own.isEmpty()) {
      const quint64 k = selfRef(die).key();
      if (!declName_.contains(k)) {
        declName_.insert(k, join(scope, own));
      }
    }
    return;
  }

  if (flag(die, DW_AT_declaration)) {
    // extern declaration or static member declaration: remember the qualified name
    if (!own.isEmpty()) {
      declName_.insert(selfRef(die).key(), join(scope, own));
    }
    return;
  }

  std::uint64_t address = 0;
  if (!staticAddress(die, address)) {
    return;   // automatic, register, optimized out, TLS ...
  }

  QString qname = own.isEmpty() ? QString() : join(scope, own);
  int     typeId   = typeOf(die);
  bool    external = flag(die, DW_AT_external);
  bool    needType = !has(die, DW_AT_type);
  // GCC LTO puts all definitions into CUs named "<artificial>": take the declaring source file
  const bool lto = cuName_.isEmpty() || cuName_ == QStringLiteral("<artificial>");
  QString file   = lto ? declFile(die) : cuName_;

  // follow the declaration chain (LTO: abstract origin -> specification -> declaration)
  DieRef spec;
  bool   more = ref(die, DW_AT_specification, spec) || ref(die, DW_AT_abstract_origin, spec);
  if (more) {
    const QString declQ = qualifiedDeclName(spec);
    if (!declQ.isEmpty()) {
      qname = declQ;
    }
  }
  for (int depth = 0; more && depth < 8; ++depth) {
    Dwarf_Die d = dieAt(spec);
    if (!d) {
      break;
    }
    if (needType && has(d, DW_AT_type)) {
      typeId   = typeOf(d);
      needType = false;
    }
    external = external || flag(d, DW_AT_external);
    if (file.isEmpty()) {
      file = declFile(d);
    }
    DieRef next;
    more = ref(d, DW_AT_specification, next) || ref(d, DW_AT_abstract_origin, next);
    dwarf_dealloc_die(d);
    spec = next;
  }
  if (qname.isEmpty()) {
    return;
  }

  const QString key = qname + QChar('@') + QString::number(address, 16);
  if (seenVars_.contains(key)) {
    return;
  }
  seenVars_.insert(key);

  Variable v;
  v.name     = qname;
  v.address  = address;
  v.type     = typeId;
  v.file     = file.isEmpty() ? cuName_ : file;
  v.external = external;
  db_.variables.push_back(std::move(v));
}


void Reader::process(Dwarf_Die die, QStringList& scope)
{
  switch (tag(die)) {
    case DW_TAG_variable :
      variable(die, scope);
      break;

    case DW_TAG_member :
      // static data member declaration inside a class (DWARF <= 4)
      if (flag(die, DW_AT_declaration) || flag(die, DW_AT_external)) {
        const QString n = name(die);
        if (!n.isEmpty()) {
          declName_.insert(selfRef(die).key(), join(scope, n));
        }
      }
      break;

    case DW_TAG_namespace : {
      QString n = name(die);
      if (n.isEmpty()) {
        n = QStringLiteral("(anonymous namespace)");
      }
      scope.push_back(n);
      walk(die, scope);
      scope.pop_back();
      break;
    }

    case DW_TAG_structure_type :
    case DW_TAG_class_type :
    case DW_TAG_union_type : {
      const QString n = name(die);
      if (!n.isEmpty()) {
        scope.push_back(n);
        walk(die, scope);   // static members and nested types
        scope.pop_back();
      }
      break;
    }

    case DW_TAG_subprogram : {
      QString n = name(die);
      if (flag(die, DW_AT_declaration)) {
        if (!n.isEmpty()) {
          declName_.insert(selfRef(die).key(), join(scope, n));
        }
        break;
      }
      // definition: function static variables are named "func::var"
      QStringList fscope;
      DieRef spec;
      if (ref(die, DW_AT_specification, spec) || ref(die, DW_AT_abstract_origin, spec)) {
        const QString q = qualifiedDeclName(spec);
        if (!q.isEmpty()) {
          fscope << q;
        }
      }
      if (fscope.isEmpty()) {
        fscope = scope;
        fscope << (n.isEmpty() ? QStringLiteral("(function)") : n);
      }
      walk(die, fscope);
      break;
    }

    case DW_TAG_lexical_block :
      walk(die, scope);
      break;

    default :
      break;
  }
}


void Reader::walk(Dwarf_Die parent, QStringList& scope)
{
  forEachChild(parent, [&](Dwarf_Die child) { process(child, scope); });
}


void Reader::readAll()
{
  // pass 1 collects the qualified names of all declarations, so references to a later CU resolve
  namesOnly_ = true;
  walkAllCus();
  namesOnly_ = false;
  walkAllCus();
}


void Reader::walkAllCus()
{
  for (;;) {
    Dwarf_Die      cu = nullptr;
    Dwarf_Unsigned headerLength = 0, typeOffset = 0, nextOffset = 0;
    Dwarf_Half     version = 0, addressSize = 0, lengthSize = 0, extSize = 0, cuType = 0;
    Dwarf_Off      abbrevOffset = 0;
    Dwarf_Sig8     signature;
    const int res = dwarf_next_cu_header_e(dbg_, 1, &cu, &headerLength, &version, &abbrevOffset, &addressSize,
                                           &lengthSize, &extSize, &signature, &typeOffset, &nextOffset, &cuType,
                                           nullptr);
    if (res != DW_DLV_OK) {
      break;   // DW_DLV_NO_ENTRY: done
    }
    if (addressSize) {
      db_.addressSize = addressSize;
    }
    cuName_ = name(cu);
    QStringList scope;
    walk(cu, scope);
    dwarf_dealloc_die(cu);
  }
}

} // namespace


bool DwarfReader::read(const QString& path, SymbolDb& db, QString* error)
{
  const QByteArray nativePath = QFile::encodeName(path);
  Dwarf_Debug dbg = nullptr;
  Dwarf_Error err = nullptr;
  int errorCount = 0;
  // errors of later calls (made with a null Dwarf_Error*) go to errorHandler, init errors to err
  const int res = dwarf_init_path(nativePath.constData(), nullptr, 0, DW_GROUPNUMBER_ANY,
                                  errorHandler, &errorCount, &dbg, &err);
  if (res == DW_DLV_NO_ENTRY) {
    if (error) {
      *error = QStringLiteral("no DWARF debug information in %1").arg(path);
    }
    return false;
  }
  if (res != DW_DLV_OK) {
    if (error) {
      *error = QStringLiteral("libdwarf: %1").arg(QString::fromLocal8Bit(dwarf_errmsg(err)));
    }
    if (err) {
      dwarf_dealloc_error(dbg, err);
    }
    if (dbg) {
      dwarf_finish(dbg);
    }
    return false;
  }
  Reader reader(dbg, db);
  reader.readAll();
  dwarf_finish(dbg);

  if (errorCount > 0) {
    db.warnings << QStringLiteral("%1 DWARF entries could not be decoded").arg(errorCount);
  }
  return true;
}

} // namespace core
