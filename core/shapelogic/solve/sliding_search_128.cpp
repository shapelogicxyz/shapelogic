// SPDX-License-Identifier: GPL-3.0-or-later
// The slide search in 128-bit keys (Key128), compiled apart from the
// other widths so that the five build side by side (cleanup item 21.1),
// with the replay of a relaxed path in these keys (slide_replay.h).
#include "shapelogic/solve/slide_level_search.h"
#include "shapelogic/solve/slide_replay.h"

namespace sl::sliding::detail {

template Tabled tableSearch<Key128>(const SlideBoard&, const TableForm&, bool, SlideSearch&,
                                 std::vector<SlideState>&);
template Tabled tableProbe<Key128>(const SlideBoard&, const TableForm&, bool, const SlideSearch&,
                                std::string*);
template Tabled tableCarry<Key128>(const SlideBoard&, const TableForm&, bool, const SlideSearch&,
                                 SlideCarryPlan&);
template std::optional<Tabled> nameSpace<Key128>(const SlideBoard&, const TableForm&,
                                              NamedSpace<Key128>&);

template Tabled replayRelaxed<Key128>(const SlideBoard&, const TableForm&,
                                   const SlideSpace<std::uint64_t>&, const std::vector<SlideState>&,
                                   RelaxedReplay&);

}  // namespace sl::sliding::detail
