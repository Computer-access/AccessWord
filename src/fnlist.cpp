#include "fnlist.h"

#include <cwctype>

namespace xl {

const wchar_t* const kFnGroups[] = {L"Most used", L"Mathematics", L"Statistics", L"Conditions", L"Looking up", L"Text", L"Date and time", L"Money", L"Information", L"Units and number systems"};
const int kFnGroupCount = 10;
enum { MA = 1, ST, CO, LO, TE, DA, MO, IN, UN };

const std::vector<FnHelp>& FnList() {
    static const std::vector<FnHelp> k = {
        {L"SUM", MA, L"adds numbers", L"ಸಂಖ್ಯೆಗಳನ್ನು ಕೂಡುತ್ತದೆ", L"Cells or numbers to add+"},
        {L"SUMIF", MA, L"adds only the cells that meet a condition", L"ಒಂದು ಷರತ್ತಿಗೆ ಸರಿಹೊಂದುವ ಸೆಲ್‌ಗಳನ್ನು ಮಾತ್ರ ಕೂಡುತ್ತದೆ", L"Cells to check;Condition, for example >100 or Ravi;Cells to add, if they are others?"},
        {L"SUMIFS", MA, L"adds the cells that meet all of several conditions", L"ಹಲವು ಷರತ್ತುಗಳಿಗೂ ಸರಿಹೊಂದುವ ಸೆಲ್‌ಗಳನ್ನು ಕೂಡುತ್ತದೆ", L"Cells to add;Cells to check+;Condition+"},
        {L"SUMPRODUCT", MA, L"multiplies cells side by side and adds the results", L"ಪಕ್ಕಪಕ್ಕದ ಸೆಲ್‌ಗಳನ್ನು ಗುಣಿಸಿ, ಆ ಎಲ್ಲ ಗುಣಲಬ್ಧಗಳನ್ನು ಕೂಡುತ್ತದೆ", L"Cells+"},
        {L"SUBTOTAL", MA, L"sum, average or count that leaves out filtered rows and other subtotals", L"ಫಿಲ್ಟರ್‌ನಿಂದ ಮರೆಯಾದ ಸಾಲುಗಳನ್ನು ಬಿಟ್ಟು ಮೊತ್ತ ಅಥವಾ ಸರಾಸರಿ", L"What to do: 9 sum, 1 average, 2 count, 4 largest, 5 smallest;Cells+"},
        {L"PRODUCT", MA, L"multiplies numbers", L"ಸಂಖ್ಯೆಗಳನ್ನು ಗುಣಿಸುತ್ತದೆ", L"Cells or numbers+"},
        {L"SUMSQ", MA, L"adds the squares of numbers", L"ಸಂಖ್ಯೆಗಳ ವರ್ಗಗಳನ್ನು ಕೂಡುತ್ತದೆ", L"Cells or numbers+"},
        {L"ROUND", MA, L"rounds a number to some decimals", L"ಸಂಖ್ಯೆಯನ್ನು ಬೇಕಾದಷ್ಟು ದಶಮಾಂಶ ಸ್ಥಾನಕ್ಕೆ ಪೂರ್ಣಗೊಳಿಸುತ್ತದೆ", L"Number;How many decimals"},
        {L"ROUNDUP", MA, L"rounds away from zero", L"ಯಾವಾಗಲೂ ಮೇಲಕ್ಕೆ ಪೂರ್ಣಗೊಳಿಸುತ್ತದೆ", L"Number;How many decimals"},
        {L"ROUNDDOWN", MA, L"rounds towards zero", L"ಯಾವಾಗಲೂ ಕೆಳಕ್ಕೆ ಪೂರ್ಣಗೊಳಿಸುತ್ತದೆ", L"Number;How many decimals"},
        {L"MROUND", MA, L"rounds to the nearest multiple, for example of 5", L"ಹತ್ತಿರದ ಅಪವರ್ತ್ಯಕ್ಕೆ, ಉದಾಹರಣೆಗೆ 5ರ ಅಪವರ್ತ್ಯಕ್ಕೆ ಪೂರ್ಣಗೊಳಿಸುತ್ತದೆ", L"Number;Multiple of"},
        {L"CEILING.MATH", MA, L"rounds up to a multiple", L"ಮುಂದಿನ ಅಪವರ್ತ್ಯಕ್ಕೆ ಮೇಲಕ್ಕೆ ಪೂರ್ಣಗೊಳಿಸುತ್ತದೆ", L"Number;Multiple of?;1 to round negative numbers away from zero?"},
        {L"FLOOR.MATH", MA, L"rounds down to a multiple", L"ಹಿಂದಿನ ಅಪವರ್ತ್ಯಕ್ಕೆ ಕೆಳಕ್ಕೆ ಪೂರ್ಣಗೊಳಿಸುತ್ತದೆ", L"Number;Multiple of?;1 to round negative numbers towards zero?"},
        {L"INT", MA, L"the whole number at or below a number", L"ಸಂಖ್ಯೆಯ ಪೂರ್ಣಾಂಕ ಭಾಗ", L"Number"},
        {L"TRUNC", MA, L"cuts the decimals off", L"ದಶಮಾಂಶ ಭಾಗವನ್ನು ಕತ್ತರಿಸುತ್ತದೆ", L"Number;How many decimals stay?"},
        {L"EVEN", MA, L"rounds up to an even number", L"ಮುಂದಿನ ಸಮ ಸಂಖ್ಯೆ", L"Number"},
        {L"ODD", MA, L"rounds up to an odd number", L"ಮುಂದಿನ ಬೆಸ ಸಂಖ್ಯೆ", L"Number"},
        {L"ABS", MA, L"a number without its minus sign", L"ಋಣ ಚಿಹ್ನೆ ಇಲ್ಲದ ಸಂಖ್ಯೆ", L"Number"},
        {L"SIGN", MA, L"1 for a positive number, -1 for a negative one", L"ಧನ ಸಂಖ್ಯೆಗೆ 1, ಋಣ ಸಂಖ್ಯೆಗೆ -1", L"Number"},
        {L"MOD", MA, L"what is left after a division", L"ಭಾಗಿಸಿದಾಗ ಉಳಿಯುವ ಶೇಷ", L"Number;Divided by"},
        {L"QUOTIENT", MA, L"the whole part of a division", L"ಭಾಗಲಬ್ಧದ ಪೂರ್ಣಾಂಕ", L"Number;Divided by"},
        {L"POWER", MA, L"a number raised to a power", L"ಸಂಖ್ಯೆಯ ಘಾತ", L"Number;Power"},
        {L"SQRT", MA, L"square root", L"ವರ್ಗಮೂಲ", L"Number"},
        {L"SQRTPI", MA, L"square root of a number times pi", L"ಸಂಖ್ಯೆ ಮತ್ತು ಪೈ ಗುಣಲಬ್ಧದ ವರ್ಗಮೂಲ", L"Number"},
        {L"EXP", MA, L"e raised to a power", L"e ಯ ಘಾತ", L"Power"},
        {L"LN", MA, L"natural logarithm", L"ಸಹಜ ಲಾಗರಿದಮ್", L"Number"},
        {L"LOG", MA, L"logarithm to a base", L"ಯಾವುದೇ ಆಧಾರದ ಲಾಗರಿದಮ್", L"Number;Base, 10 if left empty?"},
        {L"LOG10", MA, L"logarithm to base 10", L"10ರ ಆಧಾರದ ಲಾಗರಿದಮ್", L"Number"},
        {L"PI", MA, L"the number pi, 3.14159...", L"ಪೈ, 3.14159...", L""},
        {L"FACT", MA, L"factorial: 5 gives 120", L"ಕ್ರಮಗುಣಿತ: 5ಕ್ಕೆ 120", L"Number"},
        {L"GCD", MA, L"greatest common divisor", L"ಮಹತ್ತಮ ಸಾಮಾನ್ಯ ಅಪವರ್ತನ (ಮ.ಸಾ.ಅ)", L"Numbers+"},
        {L"LCM", MA, L"least common multiple", L"ಲಘುತ್ತಮ ಸಾಮಾನ್ಯ ಅಪವರ್ತ್ಯ (ಲ.ಸಾ.ಅ)", L"Numbers+"},
        {L"COMBIN", MA, L"ways to choose some things out of many, in any order", L"ಹಲವುಗಳಲ್ಲಿ ಕೆಲವನ್ನು ಆರಿಸುವ ವಿಧಗಳು (ಕ್ರಮ ಮುಖ್ಯವಲ್ಲ)", L"How many there are;How many are chosen"},
        {L"COMBINA", MA, L"ways to choose when a thing may be chosen again", L"ಒಂದನ್ನೇ ಮತ್ತೆ ಆರಿಸಬಹುದಾದಾಗ ಆರಿಸುವ ವಿಧಗಳು", L"How many there are;How many are chosen"},
        {L"PERMUT", MA, L"ways to arrange some things out of many", L"ಹಲವುಗಳಲ್ಲಿ ಕೆಲವನ್ನು ಜೋಡಿಸುವ ವಿಧಗಳು (ಕ್ರಮ ಮುಖ್ಯ)", L"How many there are;How many are arranged"},
        {L"RAND", MA, L"a random number between 0 and 1", L"0 ಮತ್ತು 1ರ ನಡುವಿನ ಯಾದೃಚ್ಛಿಕ ಸಂಖ್ಯೆ", L""},
        {L"RANDBETWEEN", MA, L"a random whole number between two numbers", L"ಎರಡು ಸಂಖ್ಯೆಗಳ ನಡುವಿನ ಯಾದೃಚ್ಛಿಕ ಪೂರ್ಣಾಂಕ", L"Smallest;Largest"},
        {L"SIN", MA, L"sine of an angle in radians", L"ರೇಡಿಯನ್‌ನಲ್ಲಿರುವ ಕೋನದ ಸೈನ್", L"Angle"},
        {L"COS", MA, L"cosine of an angle in radians", L"ರೇಡಿಯನ್‌ನಲ್ಲಿರುವ ಕೋನದ ಕೊಸೈನ್", L"Angle"},
        {L"TAN", MA, L"tangent of an angle in radians", L"ರೇಡಿಯನ್‌ನಲ್ಲಿರುವ ಕೋನದ ಟ್ಯಾಂಜೆಂಟ್", L"Angle"},
        {L"ASIN", MA, L"the angle of a sine", L"ಸೈನ್‌ನಿಂದ ಕೋನ", L"Sine"},
        {L"ACOS", MA, L"the angle of a cosine", L"ಕೊಸೈನ್‌ನಿಂದ ಕೋನ", L"Cosine"},
        {L"ATAN", MA, L"the angle of a tangent", L"ಟ್ಯಾಂಜೆಂಟ್‌ನಿಂದ ಕೋನ", L"Tangent"},
        {L"ATAN2", MA, L"the angle of a point x, y", L"x, y ಬಿಂದುವಿನ ಕೋನ", L"x;y"},
        {L"SINH", MA, L"hyperbolic sine", L"ಹೈಪರ್ಬಾಲಿಕ್ ಸೈನ್", L"Number"},
        {L"COSH", MA, L"hyperbolic cosine", L"ಹೈಪರ್ಬಾಲಿಕ್ ಕೊಸೈನ್", L"Number"},
        {L"TANH", MA, L"hyperbolic tangent", L"ಹೈಪರ್ಬಾಲಿಕ್ ಟ್ಯಾಂಜೆಂಟ್", L"Number"},
        {L"ASINH", MA, L"inverse hyperbolic sine", L"ವಿಲೋಮ ಹೈಪರ್ಬಾಲಿಕ್ ಸೈನ್", L"Number"},
        {L"ACOSH", MA, L"inverse hyperbolic cosine", L"ವಿಲೋಮ ಹೈಪರ್ಬಾಲಿಕ್ ಕೊಸೈನ್", L"Number"},
        {L"ATANH", MA, L"inverse hyperbolic tangent", L"ವಿಲೋಮ ಹೈಪರ್ಬಾಲಿಕ್ ಟ್ಯಾಂಜೆಂಟ್", L"Number"},
        {L"DEGREES", MA, L"radians to degrees", L"ರೇಡಿಯನ್ ಅನ್ನು ಡಿಗ್ರಿಗೆ", L"Angle in radians"},
        {L"RADIANS", MA, L"degrees to radians", L"ಡಿಗ್ರಿಯನ್ನು ರೇಡಿಯನ್‌ಗೆ", L"Angle in degrees"},

        {L"AVERAGE", ST, L"average of numbers", L"ಸಂಖ್ಯೆಗಳ ಸರಾಸರಿ", L"Cells or numbers+"},
        {L"AVERAGEA", ST, L"average that counts text as 0", L"ಪಠ್ಯವನ್ನು 0 ಎಂದು ಎಣಿಸುವ ಸರಾಸರಿ", L"Cells+"},
        {L"AVERAGEIF", ST, L"average of the cells that meet a condition", L"ಒಂದು ಷರತ್ತಿಗೆ ಸರಿಹೊಂದುವ ಸೆಲ್‌ಗಳ ಸರಾಸರಿ", L"Cells to check;Condition, for example >100 or Ravi;Cells to average, if they are others?"},
        {L"AVERAGEIFS", ST, L"average of the cells that meet all of several conditions", L"ಹಲವು ಷರತ್ತುಗಳಿಗೂ ಸರಿಹೊಂದುವ ಸೆಲ್‌ಗಳ ಸರಾಸರಿ", L"Cells to average;Cells to check+;Condition+"},
        {L"COUNT", ST, L"counts cells with numbers", L"ಸಂಖ್ಯೆ ಇರುವ ಸೆಲ್‌ಗಳ ಎಣಿಕೆ", L"Cells+"},
        {L"COUNTA", ST, L"counts filled cells", L"ತುಂಬಿದ ಸೆಲ್‌ಗಳ ಎಣಿಕೆ", L"Cells+"},
        {L"COUNTBLANK", ST, L"counts empty cells", L"ಖಾಲಿ ಸೆಲ್‌ಗಳ ಎಣಿಕೆ", L"Cells"},
        {L"COUNTIF", ST, L"counts the cells that meet a condition", L"ಒಂದು ಷರತ್ತಿಗೆ ಸರಿಹೊಂದುವ ಸೆಲ್‌ಗಳ ಎಣಿಕೆ", L"Cells to check;Condition, for example >100 or Ravi"},
        {L"COUNTIFS", ST, L"counts the rows that meet all of several conditions", L"ಹಲವು ಷರತ್ತುಗಳಿಗೂ ಸರಿಹೊಂದುವ ಸಾಲುಗಳ ಎಣಿಕೆ", L"Cells to check+;Condition+"},
        {L"MAX", ST, L"largest number", L"ಅತಿ ದೊಡ್ಡ ಸಂಖ್ಯೆ", L"Cells or numbers+"},
        {L"MIN", ST, L"smallest number", L"ಅತಿ ಚಿಕ್ಕ ಸಂಖ್ಯೆ", L"Cells or numbers+"},
        {L"MAXIFS", ST, L"largest number that meets conditions", L"ಷರತ್ತುಗಳಿಗೆ ಸರಿಹೊಂದುವ ಅತಿ ದೊಡ್ಡ ಸಂಖ್ಯೆ", L"Numbers;Cells to check+;Condition+"},
        {L"MINIFS", ST, L"smallest number that meets conditions", L"ಷರತ್ತುಗಳಿಗೆ ಸರಿಹೊಂದುವ ಅತಿ ಚಿಕ್ಕ ಸಂಖ್ಯೆ", L"Numbers;Cells to check+;Condition+"},
        {L"MAXA", ST, L"largest value, with text as 0", L"ಪಠ್ಯವನ್ನು 0 ಎಂದು ಎಣಿಸಿ ಅತಿ ದೊಡ್ಡದು", L"Cells+"},
        {L"MINA", ST, L"smallest value, with text as 0", L"ಪಠ್ಯವನ್ನು 0 ಎಂದು ಎಣಿಸಿ ಅತಿ ಚಿಕ್ಕದು", L"Cells+"},
        {L"LARGE", ST, L"second, third ... largest number", L"ಎರಡನೇ, ಮೂರನೇ ... ದೊಡ್ಡ ಸಂಖ್ಯೆ", L"Cells;Which one: 1 is the largest"},
        {L"SMALL", ST, L"second, third ... smallest number", L"ಎರಡನೇ, ಮೂರನೇ ... ಚಿಕ್ಕ ಸಂಖ್ಯೆ", L"Cells;Which one: 1 is the smallest"},
        {L"RANK.EQ", ST, L"rank of a number in a list, for example of marks", L"ಪಟ್ಟಿಯಲ್ಲಿ ಒಂದು ಸಂಖ್ಯೆಯ ಸ್ಥಾನ, ಉದಾಹರಣೆಗೆ ಅಂಕಗಳ ರ್‍ಯಾಂಕ್", L"Number;All the numbers;1 if the smallest is first?"},
        {L"RANK.AVG", ST, L"rank, with the average rank for equal numbers", L"ಸಮಾನ ಸಂಖ್ಯೆಗಳಿಗೆ ಸರಾಸರಿ ಸ್ಥಾನ ಕೊಡುವ ರ್‍ಯಾಂಕ್", L"Number;All the numbers;1 if the smallest is first?"},
        {L"MEDIAN", ST, L"the number in the middle", L"ಮಧ್ಯದ ಸಂಖ್ಯೆ (ಮಧ್ಯಾಂಕ)", L"Cells or numbers+"},
        {L"MODE.SNGL", ST, L"the number that comes most often", L"ಹೆಚ್ಚು ಬಾರಿ ಬರುವ ಸಂಖ್ಯೆ (ಬಹುಲಕ)", L"Cells or numbers+"},
        {L"STDEV.S", ST, L"standard deviation of a sample", L"ಮಾದರಿಯ ಪ್ರಮಾಣಿತ ವಿಚಲನೆ", L"Cells or numbers+"},
        {L"STDEV.P", ST, L"standard deviation of everything", L"ಇಡೀ ಸಮೂಹದ ಪ್ರಮಾಣಿತ ವಿಚಲನೆ", L"Cells or numbers+"},
        {L"VAR.S", ST, L"variance of a sample", L"ಮಾದರಿಯ ವ್ಯತ್ಯಯ", L"Cells or numbers+"},
        {L"VAR.P", ST, L"variance of everything", L"ಇಡೀ ಸಮೂಹದ ವ್ಯತ್ಯಯ", L"Cells or numbers+"},
        {L"PERCENTILE.INC", ST, L"the number below which a share of the numbers lies", L"ಶೇಕಡಾವಾರು ಸ್ಥಾನದ ಸಂಖ್ಯೆ (ಪರ್ಸೆಂಟೈಲ್)", L"Cells;Share from 0 to 1, for example 0.9"},
        {L"PERCENTRANK.INC", ST, L"where a number stands in a list, from 0 to 1", L"ಪಟ್ಟಿಯಲ್ಲಿ ಸಂಖ್ಯೆಯ ಶೇಕಡಾವಾರು ಸ್ಥಾನ, 0ರಿಂದ 1", L"Cells;Number;How many decimals?"},
        {L"QUARTILE.INC", ST, L"quarter points of a list", L"ಪಟ್ಟಿಯ ಚತುರ್ಥಕಗಳು", L"Cells;Which quarter, 0 to 4"},
        {L"TRIMMEAN", ST, L"average without the most extreme numbers", L"ಅತಿ ಹೆಚ್ಚು ಮತ್ತು ಅತಿ ಕಡಿಮೆಯವನ್ನು ಬಿಟ್ಟು ಸರಾಸರಿ", L"Cells;Share to leave out, for example 0.2"},
        {L"GEOMEAN", ST, L"geometric mean", L"ಗುಣೋತ್ತರ ಸರಾಸರಿ", L"Cells or numbers+"},
        {L"HARMEAN", ST, L"harmonic mean", L"ಹರಾತ್ಮಕ ಸರಾಸರಿ", L"Cells or numbers+"},
        {L"AVEDEV", ST, L"average distance from the average", L"ಸರಾಸರಿಯಿಂದ ಇರುವ ಸರಾಸರಿ ದೂರ", L"Cells or numbers+"},
        {L"DEVSQ", ST, L"sum of the squared distances from the average", L"ಸರಾಸರಿಯಿಂದ ಇರುವ ದೂರಗಳ ವರ್ಗಗಳ ಮೊತ್ತ", L"Cells or numbers+"},
        {L"SKEW", ST, L"skewness", L"ಹಂಚಿಕೆಯ ಓರೆತನ", L"Cells or numbers+"},
        {L"KURT", ST, L"kurtosis", L"ಹಂಚಿಕೆಯ ಕಕುದತೆ", L"Cells or numbers+"},
        {L"CORREL", ST, L"how strongly two lists go together, from -1 to 1", L"ಎರಡು ಪಟ್ಟಿಗಳ ಸಹಸಂಬಂಧ, -1ರಿಂದ 1", L"First list;Second list"},
        {L"COVARIANCE.P", ST, L"covariance of everything", L"ಇಡೀ ಸಮೂಹದ ಸಹವ್ಯತ್ಯಯ", L"First list;Second list"},
        {L"COVARIANCE.S", ST, L"covariance of a sample", L"ಮಾದರಿಯ ಸಹವ್ಯತ್ಯಯ", L"First list;Second list"},
        {L"SLOPE", ST, L"slope of the straight line through points", L"ಬಿಂದುಗಳ ಮೂಲಕ ಹೋಗುವ ಸರಳರೇಖೆಯ ಇಳಿಜಾರು", L"Known y values;Known x values"},
        {L"INTERCEPT", ST, L"where that line crosses x = 0", L"ಆ ರೇಖೆ x = 0 ಯನ್ನು ದಾಟುವ ಜಾಗ", L"Known y values;Known x values"},
        {L"RSQ", ST, L"how well a straight line fits, from 0 to 1", L"ಸರಳರೇಖೆ ಎಷ್ಟು ಹೊಂದುತ್ತದೆ, 0ರಿಂದ 1", L"Known y values;Known x values"},
        {L"STEYX", ST, L"standard error of that line", L"ಆ ರೇಖೆಯ ಪ್ರಮಾಣಿತ ದೋಷ", L"Known y values;Known x values"},
        {L"FORECAST.LINEAR", ST, L"the next value on a straight line", L"ಸರಳರೇಖೆಯಂತೆ ಮುಂದಿನ ಮೌಲ್ಯದ ಅಂದಾಜು", L"x to forecast for;Known y values;Known x values"},
        {L"NORM.DIST", ST, L"normal distribution", L"ಸಾಮಾನ್ಯ ವಿತರಣೆ", L"Number;Average;Standard deviation;TRUE up to the number, FALSE at it"},
        {L"NORM.S.DIST", ST, L"standard normal distribution", L"ಪ್ರಮಾಣಿತ ಸಾಮಾನ್ಯ ವಿತರಣೆ", L"Number;TRUE up to the number, FALSE at it"},
        {L"NORM.INV", ST, L"the number for a probability in a normal distribution", L"ಸಾಮಾನ್ಯ ವಿತರಣೆಯಲ್ಲಿ ಸಂಭವನೀಯತೆಯಿಂದ ಸಂಖ್ಯೆ", L"Probability;Average;Standard deviation"},
        {L"NORM.S.INV", ST, L"the number for a probability in the standard normal distribution", L"ಪ್ರಮಾಣಿತ ಸಾಮಾನ್ಯ ವಿತರಣೆಯಲ್ಲಿ ಸಂಭವನೀಯತೆಯಿಂದ ಸಂಖ್ಯೆ", L"Probability"},
        {L"STANDARDIZE", ST, L"how many standard deviations a number is from the average", L"ಸರಾಸರಿಯಿಂದ ಎಷ್ಟು ಪ್ರಮಾಣಿತ ವಿಚಲನೆ ದೂರ", L"Number;Average;Standard deviation"},

        {L"IF", CO, L"one result when a condition is true, another when not", L"ಷರತ್ತು ನಿಜವಾದರೆ ಒಂದು ಫಲಿತಾಂಶ, ಇಲ್ಲದಿದ್ದರೆ ಇನ್ನೊಂದು", L"Condition, for example B2>=35;Result if true, for example Pass;Result if not, for example Fail?"},
        {L"IFS", CO, L"the result of the first condition that is true", L"ಮೊದಲು ನಿಜವಾದ ಷರತ್ತಿನ ಫಲಿತಾಂಶ", L"Condition+;Result if true+"},
        {L"IFERROR", CO, L"another result when a formula gives an error", L"ಸೂತ್ರದಲ್ಲಿ ದೋಷ ಬಂದರೆ ಬೇರೆ ಫಲಿತಾಂಶ", L"Formula or cell;Result if it is an error"},
        {L"IFNA", CO, L"another result when nothing was found", L"ಏನೂ ಸಿಗದಿದ್ದರೆ ಬೇರೆ ಫಲಿತಾಂಶ", L"Formula or cell;Result if not found"},
        {L"AND", CO, L"true when all conditions are true", L"ಎಲ್ಲ ಷರತ್ತುಗಳೂ ನಿಜವಾದರೆ ನಿಜ", L"Condition+"},
        {L"OR", CO, L"true when one condition is true", L"ಯಾವುದಾದರೂ ಒಂದು ಷರತ್ತು ನಿಜವಾದರೆ ನಿಜ", L"Condition+"},
        {L"XOR", CO, L"true when an odd number of conditions is true", L"ಬೆಸ ಸಂಖ್ಯೆಯ ಷರತ್ತುಗಳು ನಿಜವಾದರೆ ನಿಜ", L"Condition+"},
        {L"NOT", CO, L"turns true into false and false into true", L"ನಿಜವನ್ನು ಸುಳ್ಳು, ಸುಳ್ಳನ್ನು ನಿಜ ಮಾಡುತ್ತದೆ", L"Condition"},
        {L"SWITCH", CO, L"a result for each possible value", L"ಪ್ರತಿ ಮೌಲ್ಯಕ್ಕೂ ಒಂದು ಫಲಿತಾಂಶ", L"Cell or value;If it is+;Result+"},
        {L"TRUE", CO, L"the value true", L"ನಿಜ ಎಂಬ ಮೌಲ್ಯ", L""},
        {L"FALSE", CO, L"the value false", L"ಸುಳ್ಳು ಎಂಬ ಮೌಲ್ಯ", L""},

        {L"VLOOKUP", LO, L"finds a value in the first column of a table and gives another column of that row", L"ಟೇಬಲ್‌ನ ಮೊದಲ ಕಾಲಂನಲ್ಲಿ ಹುಡುಕಿ, ಅದೇ ಸಾಲಿನ ಬೇರೆ ಕಾಲಂನ ಮೌಲ್ಯ ಕೊಡುತ್ತದೆ", L"What to find;The table;Number of the column to give, 2 is the second;FALSE for exactly this, TRUE for the nearest below?"},
        {L"HLOOKUP", LO, L"finds a value in the first row of a table and gives another row of that column", L"ಟೇಬಲ್‌ನ ಮೊದಲ ಸಾಲಿನಲ್ಲಿ ಹುಡುಕಿ, ಅದೇ ಕಾಲಂನ ಬೇರೆ ಸಾಲಿನ ಮೌಲ್ಯ ಕೊಡುತ್ತದೆ", L"What to find;The table;Number of the row to give;FALSE for exactly this, TRUE for the nearest below?"},
        {L"XLOOKUP", LO, L"finds a value in one list and gives the one beside it in another", L"ಒಂದು ಪಟ್ಟಿಯಲ್ಲಿ ಹುಡುಕಿ, ಇನ್ನೊಂದು ಪಟ್ಟಿಯ ಅದೇ ಜಾಗದ ಮೌಲ್ಯ ಕೊಡುತ್ತದೆ", L"What to find;Cells to look in;Cells to give from;Result if not found?;0 exactly, -1 next smaller, 1 next larger, 2 with * for any text?;1 from the top, -1 from the bottom?"},
        {L"LOOKUP", LO, L"finds a value in a sorted list and gives the one beside it", L"ಜೋಡಿಸಿದ ಪಟ್ಟಿಯಲ್ಲಿ ಹುಡುಕಿ ಪಕ್ಕದ ಮೌಲ್ಯ ಕೊಡುತ್ತದೆ", L"What to find;Sorted cells to look in;Cells to give from?"},
        {L"MATCH", LO, L"the place of a value in a list: 1, 2, 3 ...", L"ಪಟ್ಟಿಯಲ್ಲಿ ಮೌಲ್ಯ ಎಷ್ಟನೆಯದು", L"What to find;Cells to look in;0 for exactly this?"},
        {L"XMATCH", LO, L"the place of a value in a list, exactly or the next one", L"ಪಟ್ಟಿಯಲ್ಲಿ ಮೌಲ್ಯದ ಸ್ಥಾನ, ಸರಿಯಾಗಿ ಅಥವಾ ಹತ್ತಿರದ್ದು", L"What to find;Cells to look in;0 exactly, -1 next smaller, 1 next larger?;1 from the top, -1 from the bottom?"},
        {L"INDEX", LO, L"the value at a row and column of a table", L"ಟೇಬಲ್‌ನ ಇಂತಿಷ್ಟನೇ ಸಾಲು ಮತ್ತು ಕಾಲಂನ ಮೌಲ್ಯ", L"The table;Which row;Which column?"},
        {L"OFFSET", LO, L"the cells some rows and columns away from a cell", L"ಒಂದು ಸೆಲ್‌ನಿಂದ ಇಂತಿಷ್ಟು ಸಾಲು ಮತ್ತು ಕಾಲಂ ದೂರದಲ್ಲಿರುವ ಸೆಲ್‌ಗಳು", L"Cell to start from;Rows down, minus for up;Columns to the right, minus for left;How many rows?;How many columns?"},
        {L"INDIRECT", LO, L"the cell whose address is written as text", L"ಪಠ್ಯವಾಗಿ ಬರೆದ ವಿಳಾಸದ ಸೆಲ್‌ನ ಮೌಲ್ಯ", L"Address, for example B5 or a cell that holds it;TRUE for B5, FALSE for R5C2?"},
        {L"CHOOSE", LO, L"the first, second, third ... of some values", L"ಮೌಲ್ಯಗಳಲ್ಲಿ ಇಂತಿಷ್ಟನೆಯದು", L"Which one;Value+"},
        {L"ROW", LO, L"the number of a row", L"ಸಾಲಿನ ಸಂಖ್ಯೆ", L"Cell, this one if left empty?"},
        {L"COLUMN", LO, L"the number of a column", L"ಕಾಲಂನ ಸಂಖ್ಯೆ", L"Cell, this one if left empty?"},
        {L"ROWS", LO, L"how many rows a range has", L"ಎಷ್ಟು ಸಾಲುಗಳಿವೆ", L"Cells"},
        {L"COLUMNS", LO, L"how many columns a range has", L"ಎಷ್ಟು ಕಾಲಂಗಳಿವೆ", L"Cells"},
        {L"ADDRESS", LO, L"the name of a cell from its row and column number", L"ಸಾಲು ಮತ್ತು ಕಾಲಂ ಸಂಖ್ಯೆಯಿಂದ ಸೆಲ್‌ನ ಹೆಸರು", L"Row number;Column number;1 $A$1, 2 A$1, 3 $A1, 4 A1?;TRUE?;Name of a sheet?"},
        {L"HYPERLINK", LO, L"a web address shown as a text", L"ವೆಬ್ ವಿಳಾಸವನ್ನು ಪಠ್ಯವಾಗಿ ತೋರಿಸುತ್ತದೆ", L"Address;Text to show?"},

        {L"CONCAT", TE, L"joins texts and cells", L"ಪಠ್ಯಗಳನ್ನು ಮತ್ತು ಸೆಲ್‌ಗಳನ್ನು ಜೋಡಿಸುತ್ತದೆ", L"Text or cells+"},
        {L"TEXTJOIN", TE, L"joins texts with something between them, for example a comma", L"ನಡುವೆ ಅಲ್ಪವಿರಾಮದಂತಹ ಗುರುತು ಇಟ್ಟು ಪಠ್ಯಗಳನ್ನು ಜೋಡಿಸುತ್ತದೆ", L"What goes between, for example \", \";TRUE to leave out empty cells;Text or cells+"},
        {L"LEFT", TE, L"the first characters of a text", L"ಪಠ್ಯದ ಆರಂಭದ ಅಕ್ಷರಗಳು", L"Text;How many characters?"},
        {L"RIGHT", TE, L"the last characters of a text", L"ಪಠ್ಯದ ಕೊನೆಯ ಅಕ್ಷರಗಳು", L"Text;How many characters?"},
        {L"MID", TE, L"characters from the middle of a text", L"ಪಠ್ಯದ ನಡುವಿನ ಅಕ್ಷರಗಳು", L"Text;From which character;How many characters"},
        {L"TEXTBEFORE", TE, L"the part of a text before a mark", L"ಒಂದು ಗುರುತಿನ ಹಿಂದಿನ ಪಠ್ಯ", L"Text;Mark;Which one, if there are more?"},
        {L"TEXTAFTER", TE, L"the part of a text after a mark", L"ಒಂದು ಗುರುತಿನ ಮುಂದಿನ ಪಠ್ಯ", L"Text;Mark;Which one, if there are more?"},
        {L"LEN", TE, L"how long a text is", L"ಪಠ್ಯದ ಉದ್ದ", L"Text"},
        {L"TRIM", TE, L"takes out extra spaces", L"ಹೆಚ್ಚುವರಿ ಖಾಲಿ ಜಾಗ ತೆಗೆಯುತ್ತದೆ", L"Text"},
        {L"CLEAN", TE, L"takes out characters that cannot be printed", L"ಮುದ್ರಿಸಲಾಗದ ಅಕ್ಷರಗಳನ್ನು ತೆಗೆಯುತ್ತದೆ", L"Text"},
        {L"UPPER", TE, L"capital letters", L"ಇಂಗ್ಲಿಷ್ ದೊಡ್ಡಕ್ಷರಗಳು", L"Text"},
        {L"LOWER", TE, L"small letters", L"ಇಂಗ್ಲಿಷ್ ಸಣ್ಣಕ್ಷರಗಳು", L"Text"},
        {L"PROPER", TE, L"a capital at the start of each word", L"ಪ್ರತಿ ಪದದ ಮೊದಲ ಅಕ್ಷರ ದೊಡ್ಡದು", L"Text"},
        {L"SUBSTITUTE", TE, L"puts a new text in place of an old one", L"ಪಠ್ಯದಲ್ಲಿ ಹಳೆಯದರ ಬದಲು ಹೊಸದನ್ನು ಇಡುತ್ತದೆ", L"Text;Old text;New text;Only which one?"},
        {L"REPLACE", TE, L"puts a new text at a place", L"ಇಂತಿಷ್ಟನೇ ಅಕ್ಷರದಿಂದ ಹೊಸ ಪಠ್ಯ ಇಡುತ್ತದೆ", L"Text;From which character;How many characters go;New text"},
        {L"FIND", TE, L"the place of a text in another, capitals matter", L"ಒಂದು ಪಠ್ಯದೊಳಗೆ ಇನ್ನೊಂದು ಎಲ್ಲಿದೆ (ದೊಡ್ಡ, ಸಣ್ಣ ಅಕ್ಷರ ಬೇರೆ)", L"What to find;Text to look in;From which character?"},
        {L"SEARCH", TE, L"the place of a text in another, capitals do not matter", L"ಒಂದು ಪಠ್ಯದೊಳಗೆ ಇನ್ನೊಂದು ಎಲ್ಲಿದೆ", L"What to find;Text to look in;From which character?"},
        {L"EXACT", TE, L"true when two texts are exactly the same", L"ಎರಡು ಪಠ್ಯಗಳು ಒಂದೇ ಆಗಿದ್ದರೆ ನಿಜ", L"First text;Second text"},
        {L"REPT", TE, L"repeats a text", L"ಪಠ್ಯವನ್ನು ಪುನರಾವರ್ತಿಸುತ್ತದೆ", L"Text;How many times"},
        {L"TEXT", TE, L"a number or date as text in a format", L"ಸಂಖ್ಯೆ ಅಥವಾ ದಿನಾಂಕವನ್ನು ಬೇಕಾದ ರೂಪದ ಪಠ್ಯವಾಗಿಸುತ್ತದೆ", L"Number or date;Format, for example dd-mm-yyyy or #,##0.00"},
        {L"FIXED", TE, L"a number as text with a fixed number of decimals", L"ಸಂಖ್ಯೆಯನ್ನು ನಿಗದಿತ ದಶಮಾಂಶದ ಪಠ್ಯವಾಗಿಸುತ್ತದೆ", L"Number;How many decimals?;TRUE for no commas?"},
        {L"VALUE", TE, L"turns a text into a number", L"ಪಠ್ಯವನ್ನು ಸಂಖ್ಯೆಯಾಗಿಸುತ್ತದೆ", L"Text"},
        {L"NUMBERVALUE", TE, L"turns a text into a number, with your own decimal mark", L"ಬೇರೆ ದಶಮಾಂಶ ಗುರುತಿರುವ ಪಠ್ಯವನ್ನು ಸಂಖ್ಯೆಯಾಗಿಸುತ್ತದೆ", L"Text;Decimal mark?;Mark between thousands?"},
        {L"CHAR", TE, L"the character with a number", L"ಸಂಖ್ಯೆಗೆ ಸರಿಯಾದ ಅಕ್ಷರ", L"Number, 1 to 255"},
        {L"CODE", TE, L"the number of the first character", L"ಮೊದಲ ಅಕ್ಷರದ ಸಂಖ್ಯೆ", L"Text"},
        {L"UNICHAR", TE, L"the Unicode character with a number", L"ಸಂಖ್ಯೆಗೆ ಸರಿಯಾದ ಯುನಿಕೋಡ್ ಅಕ್ಷರ", L"Number"},
        {L"UNICODE", TE, L"the Unicode number of the first character", L"ಮೊದಲ ಅಕ್ಷರದ ಯುನಿಕೋಡ್ ಸಂಖ್ಯೆ", L"Text"},
        {L"T", TE, L"the text of a cell, nothing for a number", L"ಸೆಲ್‌ನ ಪಠ್ಯ; ಸಂಖ್ಯೆಯಾದರೆ ಖಾಲಿ", L"Cell"},

        {L"TODAY", DA, L"today's date", L"ಇಂದಿನ ದಿನಾಂಕ", L""},
        {L"NOW", DA, L"date and time now", L"ಈಗಿನ ದಿನಾಂಕ ಮತ್ತು ಸಮಯ", L""},
        {L"DATE", DA, L"a date from year, month and day", L"ವರ್ಷ, ತಿಂಗಳು, ದಿನದಿಂದ ದಿನಾಂಕ", L"Year;Month;Day"},
        {L"DATEDIF", DA, L"years, months or days between two dates, for example an age", L"ಎರಡು ದಿನಾಂಕಗಳ ನಡುವಿನ ವರ್ಷ, ತಿಂಗಳು ಅಥವಾ ದಿನ; ಉದಾಹರಣೆಗೆ ವಯಸ್ಸು", L"Earlier date;Later date, for example TODAY();Y years, M months, D days, YM months left over, MD days left over"},
        {L"DAYS", DA, L"days between two dates", L"ಎರಡು ದಿನಾಂಕಗಳ ನಡುವಿನ ದಿನಗಳು", L"Later date;Earlier date"},
        {L"YEAR", DA, L"the year of a date", L"ದಿನಾಂಕದ ವರ್ಷ", L"Date"},
        {L"MONTH", DA, L"the month of a date, 1 to 12", L"ದಿನಾಂಕದ ತಿಂಗಳು", L"Date"},
        {L"DAY", DA, L"the day of a date, 1 to 31", L"ದಿನಾಂಕದ ದಿನ", L"Date"},
        {L"WEEKDAY", DA, L"the day of the week as a number", L"ವಾರದ ಎಷ್ಟನೇ ದಿನ", L"Date;1 if Sunday is 1, 2 if Monday is 1?"},
        {L"WEEKNUM", DA, L"the week of the year", L"ವರ್ಷದ ಎಷ್ಟನೇ ವಾರ", L"Date;1 if weeks start on Sunday, 2 on Monday?"},
        {L"ISOWEEKNUM", DA, L"the week of the year by the ISO rule", L"ISO ನಿಯಮದಂತೆ ವರ್ಷದ ವಾರ", L"Date"},
        {L"EDATE", DA, L"the same day some months later or earlier", L"ಕೆಲವು ತಿಂಗಳ ನಂತರದ ಅಥವಾ ಹಿಂದಿನ ಅದೇ ದಿನ", L"Date;How many months, negative for earlier"},
        {L"EOMONTH", DA, L"the last day of a month", L"ತಿಂಗಳ ಕೊನೆಯ ದಿನ", L"Date;How many months later, 0 is this month"},
        {L"WORKDAY", DA, L"the date after some working days", L"ಇಂತಿಷ್ಟು ಕೆಲಸದ ದಿನಗಳ ನಂತರದ ದಿನಾಂಕ", L"Date;How many working days;Cells with holidays?"},
        {L"NETWORKDAYS", DA, L"working days between two dates", L"ಎರಡು ದಿನಾಂಕಗಳ ನಡುವಿನ ಕೆಲಸದ ದಿನಗಳು", L"First date;Last date;Cells with holidays?"},
        {L"DAYS360", DA, L"days between two dates in a year of 360 days", L"360 ದಿನಗಳ ವರ್ಷದಂತೆ ಎರಡು ದಿನಾಂಕಗಳ ನಡುವಿನ ದಿನಗಳು", L"Earlier date;Later date;TRUE for the European rule?"},
        {L"YEARFRAC", DA, L"part of a year between two dates", L"ಎರಡು ದಿನಾಂಕಗಳ ನಡುವೆ ಎಷ್ಟು ವರ್ಷ (ಭಿನ್ನರಾಶಿ)", L"Earlier date;Later date;1 counts the real days?"},
        {L"TIME", DA, L"a time from hour, minute and second", L"ಗಂಟೆ, ನಿಮಿಷ, ಸೆಕೆಂಡಿನಿಂದ ಸಮಯ", L"Hour;Minute;Second"},
        {L"HOUR", DA, L"the hour of a time", L"ಸಮಯದ ಗಂಟೆ", L"Time"},
        {L"MINUTE", DA, L"the minute of a time", L"ಸಮಯದ ನಿಮಿಷ", L"Time"},
        {L"SECOND", DA, L"the second of a time", L"ಸಮಯದ ಸೆಕೆಂಡು", L"Time"},
        {L"DATEVALUE", DA, L"turns a text into a date", L"ಪಠ್ಯವನ್ನು ದಿನಾಂಕವಾಗಿಸುತ್ತದೆ", L"Text"},
        {L"TIMEVALUE", DA, L"turns a text into a time", L"ಪಠ್ಯವನ್ನು ಸಮಯವಾಗಿಸುತ್ತದೆ", L"Text"},

        {L"PMT", MO, L"the instalment (EMI) of a loan", L"ಸಾಲದ ಕಂತು (EMI)", L"Interest for one instalment, for example 9%/12;How many instalments;Amount of the loan;Left at the end?;1 if paid at the start of the month?"},
        {L"IPMT", MO, L"the interest in one instalment", L"ಒಂದು ಕಂತಿನಲ್ಲಿ ಬಡ್ಡಿಯ ಭಾಗ", L"Interest for one instalment;Which instalment;How many instalments;Amount of the loan;Left at the end?;1 if paid at the start?"},
        {L"PPMT", MO, L"the part of the loan paid back in one instalment", L"ಒಂದು ಕಂತಿನಲ್ಲಿ ಅಸಲಿನ ಭಾಗ", L"Interest for one instalment;Which instalment;How many instalments;Amount of the loan;Left at the end?;1 if paid at the start?"},
        {L"CUMIPMT", MO, L"interest paid from one instalment to another", L"ಒಂದು ಕಂತಿನಿಂದ ಇನ್ನೊಂದು ಕಂತಿನವರೆಗೆ ಕಟ್ಟಿದ ಬಡ್ಡಿ", L"Interest for one instalment;How many instalments;Amount of the loan;From which instalment;To which instalment;0 paid at the end, 1 at the start"},
        {L"CUMPRINC", MO, L"loan paid back from one instalment to another", L"ಒಂದು ಕಂತಿನಿಂದ ಇನ್ನೊಂದು ಕಂತಿನವರೆಗೆ ತೀರಿದ ಅಸಲು", L"Interest for one instalment;How many instalments;Amount of the loan;From which instalment;To which instalment;0 paid at the end, 1 at the start"},
        {L"NPER", MO, L"how many instalments a loan needs", L"ಸಾಲ ತೀರಲು ಎಷ್ಟು ಕಂತು ಬೇಕು", L"Interest for one instalment;Instalment, with a minus;Amount of the loan;Left at the end?;1 if paid at the start?"},
        {L"RATE", MO, L"the interest rate of a loan or saving", L"ಸಾಲ ಅಥವಾ ಉಳಿತಾಯದ ಬಡ್ಡಿದರ", L"How many instalments;Instalment, with a minus;Amount of the loan;Left at the end?;1 if paid at the start?;Guess?"},
        {L"FV", MO, L"what savings grow to", L"ಉಳಿತಾಯ ಕೊನೆಗೆ ಎಷ್ಟಾಗುತ್ತದೆ", L"Interest for one period;How many periods;Paid in each period, with a minus;Paid in at the start, with a minus?;1 if paid at the start?"},
        {L"PV", MO, L"what later payments are worth today", L"ಮುಂದಿನ ಪಾವತಿಗಳ ಇಂದಿನ ಮೌಲ್ಯ", L"Interest for one period;How many periods;Paid in each period;Paid at the end?;1 if paid at the start?"},
        {L"NPV", MO, L"today's value of different yearly amounts", L"ಬೇರೆಬೇರೆ ವಾರ್ಷಿಕ ಮೊತ್ತಗಳ ಇಂದಿನ ಮೌಲ್ಯ", L"Interest rate;Amounts+"},
        {L"IRR", MO, L"yearly gain of an investment", L"ಹೂಡಿಕೆಯ ವಾರ್ಷಿಕ ಲಾಭದ ದರ", L"Cells with the amounts, the first one negative;Guess?"},
        {L"MIRR", MO, L"yearly gain with own rates for borrowing and saving", L"ಸಾಲ ಮತ್ತು ಮರುಹೂಡಿಕೆಯ ದರದೊಂದಿಗೆ ಲಾಭದ ದರ", L"Cells with the amounts;Rate for borrowing;Rate for saving"},
        {L"XNPV", MO, L"today's value of amounts on given dates", L"ನಿರ್ದಿಷ್ಟ ದಿನಾಂಕಗಳ ಮೊತ್ತಗಳ ಇಂದಿನ ಮೌಲ್ಯ", L"Interest rate;Cells with the amounts;Cells with the dates"},
        {L"XIRR", MO, L"yearly gain of amounts on given dates", L"ನಿರ್ದಿಷ್ಟ ದಿನಾಂಕಗಳ ಹೂಡಿಕೆಯ ವಾರ್ಷಿಕ ಲಾಭದ ದರ", L"Cells with the amounts;Cells with the dates;Guess?"},
        {L"EFFECT", MO, L"the real yearly interest when it is added several times a year", L"ವರ್ಷಕ್ಕೆ ಹಲವು ಬಾರಿ ಸೇರುವ ಬಡ್ಡಿಯ ನಿಜವಾದ ವಾರ್ಷಿಕ ದರ", L"Stated yearly rate;Times a year"},
        {L"NOMINAL", MO, L"the stated yearly interest from the real one", L"ನಿಜವಾದ ದರದಿಂದ ಹೇಳಲಾದ ವಾರ್ಷಿಕ ದರ", L"Real yearly rate;Times a year"},
        {L"RRI", MO, L"the yearly growth between two amounts", L"ಎರಡು ಮೊತ್ತಗಳ ನಡುವಿನ ಬೆಳವಣಿಗೆಯ ದರ", L"How many periods;Amount at the start;Amount at the end"},
        {L"PDURATION", MO, L"how long an amount needs to grow to another", L"ಒಂದು ಮೊತ್ತ ಇನ್ನೊಂದಾಗಲು ಬೇಕಾದ ಅವಧಿ", L"Interest rate;Amount now;Amount wanted"},
        {L"SLN", MO, L"yearly loss of value, the same each year", L"ಪ್ರತಿ ವರ್ಷ ಒಂದೇ ರೀತಿಯ ಸವಕಳಿ", L"Price;Value at the end;Years"},
        {L"SYD", MO, L"loss of value, more in the first years", L"ಮೊದಲ ವರ್ಷಗಳಲ್ಲಿ ಹೆಚ್ಚು ಇರುವ ಸವಕಳಿ", L"Price;Value at the end;Years;Which year"},
        {L"DDB", MO, L"loss of value by double rate", L"ದುಪ್ಪಟ್ಟು ದರದ ಸವಕಳಿ", L"Price;Value at the end;Years;Which year;Rate, 2 if left empty?"},

        {L"ISBLANK", IN, L"true when a cell is empty", L"ಸೆಲ್ ಖಾಲಿ ಇದ್ದರೆ ನಿಜ", L"Cell"},
        {L"ISNUMBER", IN, L"true for a number", L"ಸಂಖ್ಯೆಯಾದರೆ ನಿಜ", L"Cell"},
        {L"ISTEXT", IN, L"true for a text", L"ಪಠ್ಯವಾದರೆ ನಿಜ", L"Cell"},
        {L"ISNONTEXT", IN, L"true for anything but text", L"ಪಠ್ಯ ಅಲ್ಲದಿದ್ದರೆ ನಿಜ", L"Cell"},
        {L"ISLOGICAL", IN, L"true for TRUE or FALSE", L"TRUE ಅಥವಾ FALSE ಆದರೆ ನಿಜ", L"Cell"},
        {L"ISERROR", IN, L"true for an error", L"ದೋಷವಾದರೆ ನಿಜ", L"Cell"},
        {L"ISERR", IN, L"true for an error other than #N/A", L"#N/A ಬಿಟ್ಟು ಬೇರೆ ದೋಷವಾದರೆ ನಿಜ", L"Cell"},
        {L"ISNA", IN, L"true for #N/A, not found", L"#N/A (ಸಿಗಲಿಲ್ಲ) ಆದರೆ ನಿಜ", L"Cell"},
        {L"ISREF", IN, L"true for a reference to a cell", L"ಸೆಲ್‌ನ ಉಲ್ಲೇಖವಾದರೆ ನಿಜ", L"Value"},
        {L"ISEVEN", IN, L"true for an even number", L"ಸಮ ಸಂಖ್ಯೆಯಾದರೆ ನಿಜ", L"Number"},
        {L"ISODD", IN, L"true for an odd number", L"ಬೆಸ ಸಂಖ್ಯೆಯಾದರೆ ನಿಜ", L"Number"},
        {L"TYPE", IN, L"the kind of a value: 1 number, 2 text, 4 true or false, 16 error", L"ಮೌಲ್ಯದ ಬಗೆ: 1 ಸಂಖ್ಯೆ, 2 ಪಠ್ಯ, 4 ನಿಜ ಅಥವಾ ಸುಳ್ಳು, 16 ದೋಷ", L"Cell or value"},
        {L"N", IN, L"a value as a number", L"ಮೌಲ್ಯವನ್ನು ಸಂಖ್ಯೆಯಾಗಿ ಕೊಡುತ್ತದೆ", L"Value"},
        {L"NA", IN, L"the error #N/A, not available", L"#N/A ದೋಷ", L""},

        {L"CONVERT", UN, L"changes units: km to mi, kg to lbm, C to F ...", L"ಅಳತೆ ಬದಲಿಸುತ್ತದೆ: ಕಿ.ಮೀ, ಮೈಲಿ, ಕೆ.ಜಿ, ಪೌಂಡ್ ...", L"Number;From, for example km, kg, C, l, m2;To, for example mi, lbm, F, gal, ft2"},
        {L"ROMAN", UN, L"Roman numerals", L"ರೋಮನ್ ಅಂಕಿಗಳು", L"Number"},
        {L"ARABIC", UN, L"the number of Roman numerals", L"ರೋಮನ್ ಅಂಕಿಗಳಿಂದ ಸಂಖ್ಯೆ", L"Roman numerals"},
        {L"BASE", UN, L"a number in another base", L"ಸಂಖ್ಯೆಯನ್ನು ಬೇರೆ ಆಧಾರದಲ್ಲಿ ಬರೆಯುತ್ತದೆ", L"Number;Base, 2 to 36;At least how many digits?"},
        {L"DECIMAL", UN, L"the number written in another base", L"ಬೇರೆ ಆಧಾರದಲ್ಲಿ ಬರೆದುದರ ಸಂಖ್ಯೆ", L"Digits;Base, 2 to 36"},
        {L"DEC2BIN", UN, L"decimal to binary", L"ದಶಮಾನದಿಂದ ದ್ವಿಮಾನ", L"Number;How many digits?"},
        {L"DEC2OCT", UN, L"decimal to octal", L"ದಶಮಾನದಿಂದ ಅಷ್ಟಮಾನ", L"Number;How many digits?"},
        {L"DEC2HEX", UN, L"decimal to hexadecimal", L"ದಶಮಾನದಿಂದ ಷೋಡಶಮಾನ", L"Number;How many digits?"},
        {L"BIN2DEC", UN, L"binary to decimal", L"ದ್ವಿಮಾನದಿಂದ ದಶಮಾನ", L"Binary number"},
        {L"OCT2DEC", UN, L"octal to decimal", L"ಅಷ್ಟಮಾನದಿಂದ ದಶಮಾನ", L"Octal number"},
        {L"HEX2DEC", UN, L"hexadecimal to decimal", L"ಷೋಡಶಮಾನದಿಂದ ದಶಮಾನ", L"Hexadecimal number"},
    };
    return k;
}

bool FnMostUsed(const std::wstring& name) {
    for (const wchar_t* n : {L"SUM", L"AVERAGE", L"COUNT", L"COUNTA", L"MAX", L"MIN", L"IF", L"IFERROR", L"SUMIF", L"COUNTIF", L"SUMIFS", L"VLOOKUP", L"XLOOKUP", L"ROUND",
                             L"RANK.EQ", L"TODAY", L"DATE", L"DATEDIF", L"CONCAT", L"TEXT", L"LEFT", L"RIGHT", L"TRIM", L"PMT"}) if (name == n) return true;
    return false;
}

const wchar_t* FnWords(const std::wstring& name) {
    static const wchar_t* const k[][2] = {
        {L"SUM", L"total add plus ಒಟ್ಟು ಕೂಡಿಸು ಸಂಕಲನ"},
        {L"SUMIF", L"total add ಒಟ್ಟು ಕೂಡಿಸು"},
        {L"SUMIFS", L"total add ಒಟ್ಟು ಕೂಡಿಸು"},
        {L"SUBTOTAL", L"filter ಒಟ್ಟು ಫಿಲ್ಟರ್"},
        {L"SUMPRODUCT", L"total ಒಟ್ಟು"},
        {L"AVERAGE", L"mean ಅವರೇಜ್"},
        {L"COUNT", L"how many number of ಎಷ್ಟು"},
        {L"COUNTA", L"how many ಎಷ್ಟು"},
        {L"COUNTIF", L"how many ಎಷ್ಟು"},
        {L"COUNTIFS", L"how many ಎಷ್ಟು"},
        {L"MAX", L"highest biggest maximum ಗರಿಷ್ಠ ಹೆಚ್ಚು"},
        {L"MIN", L"lowest minimum ಕನಿಷ್ಠ ಕಡಿಮೆ"},
        {L"IF", L"condition when pass fail ಷರತ್ತು ಆದರೆ"},
        {L"IFS", L"condition grade ಷರತ್ತು ಶ್ರೇಣಿ"},
        {L"IFERROR", L"mistake ದೋಷ ತಪ್ಪು"},
        {L"VLOOKUP", L"search lookup ಹುಡುಕು"},
        {L"XLOOKUP", L"search lookup ಹುಡುಕು"},
        {L"HLOOKUP", L"search lookup ಹುಡುಕು"},
        {L"INDEX", L"lookup"},
        {L"OFFSET", L"lookup away move"},
        {L"INDIRECT", L"lookup address reference"},
        {L"MATCH", L"search position ಹುಡುಕು ಸ್ಥಾನ"},
        {L"PMT", L"emi loan instalment installment ಸಾಲ ಕಂತು ಇಎಂಐ"},
        {L"IPMT", L"emi loan ಸಾಲ ಕಂತು"},
        {L"PPMT", L"emi loan ಸಾಲ ಕಂತು"},
        {L"FV", L"deposit savings ಠೇವಣಿ ಉಳಿತಾಯ"},
        {L"RATE", L"interest ಬಡ್ಡಿ"},
        {L"TODAY", L"current date ಇಂದು ಇವತ್ತು ದಿನಾಂಕ"},
        {L"NOW", L"current time ಈಗ ಸಮಯ"},
        {L"DATEDIF", L"age difference years ವಯಸ್ಸು ವ್ಯತ್ಯಾಸ"},
        {L"DAYS", L"difference ವ್ಯತ್ಯಾಸ"},
        {L"CONCAT", L"join combine ಜೋಡಿಸು ಸೇರಿಸು"},
        {L"TEXTJOIN", L"join combine ಜೋಡಿಸು ಸೇರಿಸು"},
        {L"UPPER", L"capital big"},
        {L"LOWER", L"small"},
        {L"PROPER", L"capital name ಹೆಸರು"},
        {L"TRIM", L"space clean ಜಾಗ"},
        {L"LEN", L"length ಉದ್ದ"},
        {L"SUBSTITUTE", L"replace ಬದಲಿಸು"},
        {L"REPLACE", L"ಬದಲಿಸು"},
        {L"RANK.EQ", L"rank position ರ್ಯಾಂಕ್ ಸ್ಥಾನ"},
        {L"MEDIAN", L"middle ಮಧ್ಯ"},
        {L"MOD", L"remainder ಶೇಷ"},
        {L"POWER", L"exponent"},
        {L"SQRT", L"root"},
        {L"PRODUCT", L"multiply times ಗುಣಿಸು ಗುಣಾಕಾರ"},
        {L"QUOTIENT", L"divide ಭಾಗಿಸು ಭಾಗಾಕಾರ"}};
    for (auto& x : k) if (name == x[0]) return x[1];
    return L"";
}

const wchar_t* FnSameAs(const std::wstring& name) {
    static const wchar_t* const k[][2] = {{L"STDEV", L"STDEV.S"}, {L"STDEVP", L"STDEV.P"}, {L"VAR", L"VAR.S"}, {L"VARP", L"VAR.P"}, {L"MODE", L"MODE.SNGL"}, {L"RANK", L"RANK.EQ"},
        {L"PERCENTILE", L"PERCENTILE.INC"}, {L"QUARTILE", L"QUARTILE.INC"}, {L"PERCENTRANK", L"PERCENTRANK.INC"}, {L"CONCATENATE", L"CONCAT"}, {L"CEILING", L"CEILING.MATH"}, {L"FLOOR", L"FLOOR.MATH"},
        {L"PEARSON", L"CORREL"}, {L"COVAR", L"COVARIANCE.P"}, {L"FORECAST", L"FORECAST.LINEAR"}, {L"NORMDIST", L"NORM.DIST"}, {L"NORMSDIST", L"NORM.S.DIST"}, {L"NORMINV", L"NORM.INV"}, {L"NORMSINV", L"NORM.S.INV"}};
    for (auto& x : k) if (name == x[0]) return x[1];
    return nullptr;
}

std::vector<FnNeed> FnNeeds(const FnHelp& f, size_t most) {
    std::vector<FnNeed> o, again;
    std::wstring s = f.needs, cur;
    if (s.empty()) return o;
    for (wchar_t c : s + L";") {
        if (c != L';') { cur += c; continue; }
        FnNeed n;
        bool more = cur.back() == L'+';
        n.optional = cur.back() == L'?';
        if (more || n.optional) cur.pop_back();
        n.text = cur;
        o.push_back(n);
        if (more) { n.optional = true; again.push_back(n); }
        cur.clear();
    }
    for (int k = 2; !again.empty() && o.size() + again.size() <= most; ++k)
        for (auto& a : again) o.push_back({a.text + L", " + std::to_wstring(k), true});
    if (o.size() > most) o.resize(most);
    return o;
}

std::wstring FnPattern(const FnHelp& f) {
    std::wstring o = std::wstring(f.name) + L"(";
    auto n = FnNeeds(f, 12);
    bool more = std::wstring(f.needs).find(L'+') != std::wstring::npos;
    bool first = true;
    for (auto& x : n) {
        std::wstring t = x.text;
        if (more && t.size() > 3 && t[t.size() - 3] == L',' && t.back() == L'2') { o += L", ..."; break; }
        size_t c = t.find_first_of(L",:");
        if (c != std::wstring::npos && c > 1) t = t.substr(0, c);
        t[0] = (wchar_t)towlower(t[0]);
        o += (first ? L"" : L", ") + (x.optional ? L"[" + t + L"]" : t);
        first = false;
    }
    return o + L")";
}

}  // namespace xl
