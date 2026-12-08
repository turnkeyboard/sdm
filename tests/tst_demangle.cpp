// SPDX-License-Identifier: GPL-3.0-or-later
// This file is part of SDM - Serial Debug Monitor.
//
// Demangler for ELF symbol table objects, expected values from GNU c++filt.

#include "util/Demangle.h"

#include <QTest>

class TstDemangle : public QObject
{
  Q_OBJECT

private slots:
  void demangle_data()
  {
    QTest::addColumn<QString>("symbol");
    QTest::addColumn<QString>("expected");   // empty: not demangled
    const auto row = [](const char* s, const char* e) { QTest::newRow(s) << QString(s) << QString(e); };

    // special names, as found in firmware symbol tables
    row("_ZTVN3mcu4uartE", "vtable for mcu::uart");
    row("_ZGVZN3hal3dev6createEvE4_cpu", "guard variable for hal::dev::create()::_cpu");
    row("__ZGVZN3hal3dev6createEvE4_cpu", "guard variable for hal::dev::create()::_cpu");   // RX: extra '_'
    row("__ZTV14init_task_type", "vtable for init_task_type");
    row("_ZTI8app_type", "typeinfo for app_type");
    row("_ZTS8app_type", "typeinfo name for app_type");
    row("_ZTVSt9exception", "vtable for std::exception");
    row("_ZGVZ4mainE1x", "guard variable for main::x");

    // data and function names
    row("_ZN3app8g_sensorE", "app::g_sensor");
    row("_ZZN3mcu4gpio8polarityEvE9_polarity", "mcu::gpio::polarity()::_polarity");
    row("_ZN12_GLOBAL__N_16hiddenE", "(anonymous namespace)::hidden");
    row("_ZZN3foo3barERKS_E1x", "foo::bar(foo const&)::x");
    row("_ZN1N1fEPKcRS_", "N::f(char const*, N&)");
    row("_ZZ4mainE1x_0", "main::x");
    row("_ZN2ns1CC2Ev", "ns::C::C()");
    row("_ZN2ns1CD1Ev", "ns::C::~C()");
    row("_ZNK2ns1C3getEv", "ns::C::get() const");
    row("_ZN5Outer5InnerIiLj4EE5valueE", "Outer::Inner<int, 4u>::value");
    row("_ZZN3foo3barEvEs", "foo::bar()::string literal");
    row("_ZNSt6vectorIiSaIiEE5beginEv", "std::vector<int, std::allocator<int> >::begin()");
    row("_ZN2ns3MapINS_3KeyES1_E5countE", "ns::Map<ns::Key, ns::Key>::count");
    row("_ZZN2ns1CIcE3getEvE5cache", "ns::C<char>::get()::cache");
    row("_ZN2nsL5countE", "ns::count");
    row("_ZZN1A1fIiEEvT_E1x", "A::f<int>(int)::x");
    row("_ZZN3foo3barEvE1x.lto_priv.0", "foo::bar()::x [clone .lto_priv.0]");

    // not mangled or not supported: unchanged
    row("main", "");
    row("_CSWTCH.276", "");
    row("___clz_tab", "");
    row("_Z", "");
    row("_ZN3fooE#", "");           // trailing garbage
    row("_ZN99fooE", "");           // length beyond the end
    row("_ZTv0_n12_N1A1fEv", "");   // virtual thunk
    row("_ZN1AS5_E", "");           // unknown substitution
  }

  void demangle()
  {
    QFETCH(QString, symbol);
    QFETCH(QString, expected);
    const auto d = util::demangle(symbol.toStdString());
    if (expected.isEmpty()) {
      QVERIFY2(!d, d ? d->c_str() : "");
      QCOMPARE(util::demangled(symbol), symbol);
    }
    else {
      QVERIFY(d.has_value());
      QCOMPARE(QString::fromStdString(*d), expected);
      QCOMPARE(util::demangled(symbol), expected);
    }
  }

  // deep nesting must not overflow the stack
  void malformed()
  {
    std::string deep = "_Z1f";
    for (int i = 0; i < 10000; ++i) {
      deep += 'P';
    }
    deep += 'i';
    QVERIFY(!util::demangle(deep));
    QVERIFY(!util::demangle(std::string("_ZN") + std::string(5000, 'N')));
  }
};

QTEST_GUILESS_MAIN(TstDemangle)
#include "tst_demangle.moc"
