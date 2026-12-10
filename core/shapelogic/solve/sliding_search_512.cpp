// SPDX-License-Identifier: GPL-3.0-or-later
// The slide search in 512-bit keys (BigKey<8>), compiled apart from the
// other widths so that the five build side by side (cleanup item 21.1),
// with the replay of a relaxed path in these keys (slide_replay.h).
#include "shapelogic/solve/slide_level_search.h"
#include "shapelogic/solve/slide_replay.h"

namespace sl::sliding::detail {

template Tabled tableSearch<BigKey<8>>(const SlideBoard&, const TableForm&, bool, SlideSearch&,
                                 std::vector<SlideState>&);
template Tabled tableProbe<BigKey<8>>(const SlideBoard&, const TableForm&, bool, const SlideSearch&,
                                std::string*);
template Tabled tableCarry<BigKey<8>>(const SlideBoard&, const TableForm&, bool, const SlideSearch&,
                                 SlideCarryPlan&);
template std::optional<Tabled> nameSpace<BigKey<8>>(const SlideBoard&, const TableForm&,
                                              NamedSpace<BigKey<8>>&);

template Tabled replayRelaxed<BigKey<8>>(const SlideBoard&, const TableForm&,
                                   const SlideSpace<std::uint64_t>&, const std::vector<SlideState>&,
                                   RelaxedReplay&);

}  // namespace sl::sliding::detail
