#pragma once

#include "maix_err.hpp"

namespace maix::peripheral::pinmap
{
    inline err::Err set_pin_function(const char *, const char *) { return err::ERR_NONE; }
}
