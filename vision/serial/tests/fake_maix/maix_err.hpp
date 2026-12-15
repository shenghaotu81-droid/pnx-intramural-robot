#pragma once

#include <string>

namespace maix::err
{
    enum Err { ERR_NONE = 0, ERR_NOT_OPEN = 6, ERR_IO = 14 };
    inline std::string to_str(Err error) { return std::to_string(error); }
}
