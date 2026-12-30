#include "trysac/save_game_serializer/errors.hpp"

namespace trysac::save_game_serializer {

SaveError::SaveError(SaveErrorCode code, const std::string& message) : std::runtime_error(message), code_(code) {}

SaveErrorCode SaveError::code() const noexcept { return code_; }

}  // namespace trysac::save_game_serializer
