// the port's own settings, in settings.toml beside the exe through app::kGame.options
#pragma once

namespace game {

inline constexpr bool kSkipIntrosDefault = true;
inline bool skip_intros = kSkipIntrosDefault;  // the publisher and studio logos and the intro film at boot

}  // namespace game
