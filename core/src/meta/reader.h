#pragma once

#include "core/src/buffer.h"
#include "core/src/meta/common.h"
#include <tape/core/meta_reader.h>

struct tape_meta_reader {
  tape_meta meta;   // complete after finish
  tape_buffer tail; // start of a record cut by the end of a part
};
