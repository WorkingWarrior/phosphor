#include "host.h"

namespace scenes {

static const Host *cur = nullptr;

void setHost(const Host &host) { cur = &host; }
const Host &host() { return *cur; }

}  // namespace scenes
