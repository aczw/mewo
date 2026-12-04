#include "impl/project/format.hpp"

namespace mewo::impl {

std::string pass_path(std::string_view pass_name) {
  return std::string(kPassesDir) + "/" + std::string(pass_name) + std::string(kPassExtension);
}

}  // namespace mewo::impl
