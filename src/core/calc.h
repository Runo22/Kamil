#pragma once

// Arithmetic typed into the search box, shown on the conversion card: "12*8+3", "(1024-16)/4",
// "= 0x1F << 3".
//
//   + - * / %  ( )  ** (power)      as usual; / of whole numbers gives a fraction when it does not come out even
//   20%                             a percentage: "1200*20%" is 240, "1200 + 20%" is 1440 ("17 % 5" is the remainder)
//   << >> & | ~                     on whole numbers (64 bits)
//   ^                               xor beside hex / binary numbers and the operators above, else power: the
//                                   card says which
//   0x1F  0b1011  0o17  1e-3        hexadecimal input gives a hexadecimal result
//   1,5  1.5                        both are decimal points; "1,000" is a thousand in English

#include <optional>
#include <string_view>

#include "core/units.h"

namespace kamil {

// nullopt when `text` is not a calculation: at least one operator between two numbers. A '=' in front says
// that it is one ("= 10-5"; without it the card is weak, core/units.h). An operator or '(' still open at the
// end is ignored: the card stays while "12*8+3" is typed.
std::optional<Conversion> calculate(std::wstring_view text, const ConversionOptions& options = {});

}  // namespace kamil
