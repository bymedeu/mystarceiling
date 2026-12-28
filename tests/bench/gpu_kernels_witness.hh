#pragma once

#include <mystarceiling/render/appearance_trial.hh>

#include <array>

namespace msc::bench::test
{
    // Generated fixture entries 806345, 908520, 931395, 939385: the first four
    // large-fixture native-cosine witnesses. Preserve the inputs, rather than
    // retuning keys.
    inline const std::array twinkle_witnesses{
        render::TrialStar{
            {.021580574965715436, .93378923468461938, -.35717214892998306},
            0,
            {},
            {1483829381U, 2929209157U}},
        render::TrialStar{
            {-.62827200757305279, .48510748457226194, -.60823105224256557},
            0,
            {},
            {2732904114U, 2323337372U}},
        render::TrialStar{
            {.94878312361017381, .26602819530984301, -.17041004563320095},
            0,
            {},
            {3436085421U, 1323518679U}},
        render::TrialStar{
            {.72884593838720768, .68017461985662542, .078396968049572635},
            0,
            {},
            {1926706914U, 37160708U}}};
} // namespace msc::bench::test
