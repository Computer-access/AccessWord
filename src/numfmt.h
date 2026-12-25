// Excel number formats: showing a number as Excel shows it, and reading what the user types.
#pragma once
#include <cstdint>
#include <string>

namespace xl {

enum VType : uint8_t { V_EMPTY = 0, V_NUM, V_STR, V_BOOL, V_ERR };
enum ErrCode { E_NULL = 1, E_DIV0, E_VALUE, E_REF, E_NAME, E_NUM, E_NA, E_SPILL, E_CALC };

struct Value {
    VType t = V_EMPTY;
    double n = 0;       // number, 0/1 for a logical value, ErrCode for an error
    std::wstring s;
    static Value Num(double v) { Value x; x.t = V_NUM; x.n = v; return x; }
    static Value Str(std::wstring v) { Value x; x.t = V_STR; x.s = std::move(v); return x; }
    static Value Bool(bool v) { Value x; x.t = V_BOOL; x.n = v ? 1 : 0; return x; }
    static Value Error(int e) { Value x; x.t = V_ERR; x.n = e; return x; }
    bool IsErr() const { return t == V_ERR; }
};

const wchar_t* ErrText(int e);       // "#DIV/0!"
int ErrFromText(const std::wstring& s);  // 0 when it is not an error value

// Set from Windows at the start; the self-test uses the values given here.
struct NumLocale {
    std::wstring shortDate = L"dd-mm-yyyy";  // Excel's format 14
    bool indianGroups = false;               // 12,34,567
    int dateOrder = 1;                       // typed dates: 0 month first, 1 day first, 2 year first
};
extern NumLocale g_numLocale;

const wchar_t* BuiltinFormat(int id);    // nullptr when Excel has no such built-in format
int BuiltinFormatId(const std::wstring& code);  // -1 when it is not built in
bool IsDateFormat(const std::wstring& code);

std::wstring GeneralNumber(double v);
std::wstring FullNumber(double v);       // all digits, as in Excel's formula bar
std::wstring FormatValue(const Value& v, const std::wstring& code, bool date1904);

double RoundDec(double v, int decimals); // rounds as Excel does (half away from zero, on 15 digits)

void SerialToDate(double serial, bool date1904, int& y, int& m, int& d);
double DateToSerial(int y, int m, int d, bool date1904);  // months and days may run over
int WeekdayOf(double serial, bool date1904);              // 0 Sunday .. 6 Saturday

// What a typed text means. fmt is the number format Excel gives a General cell for it ("" = none).
Value ParseEntry(const std::wstring& text, std::wstring& fmt, bool date1904, int thisYear);
bool ParseNumber(const std::wstring& text, double& v);    // plain numbers, for text used in a calculation

}  // namespace xl
