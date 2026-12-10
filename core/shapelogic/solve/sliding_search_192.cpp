// SPDX-License-Identifier: GPL-3.0-or-later
// The slide search in 192-bit keys (BigKey<3>), compiled apart from the
// other widths so that the five build side by side (cleanup item 21.1),
// with the replay of a relaxed path in these keys (slide_replay.h).
#include "shapelogic/solve/slide_level_search.h"
#include "shapelogic/solve/slide_replay.h"

namespace sl::sliding::detail {

template Tabled tableSearch<BigKey<3>>(const SlideBoard&, const TableForm&, bool, SlideSearch&,
                                 std::vector<SlideState>&);
template Tabled tableProbe<BigKey<3>>(const SlideBoard&, const TableForm&, bool, const SlideSearch&,
                                std::string*);
template Tabled tableCarry<BigKey<3>>(const SlideBoard&, const TableForm&, bool, const SlideSearch&,
                                 SlideCarryPlan&);
template std::optional<Tabled> nameSpace<BigKey<3>>(const SlideBoard&, const TableForm&,
                                              NamedSpace<BigKey<3>>&);

template Tabled replayRelaxed<BigKey<3>>(const SlideBoard&, const TableForm&,
                                   const SlideSpace<std::uint64_t>&, const std::vector<SlideState>&,
                                   RelaxedReplay&);

}  // namespace sl::sliding::detail
