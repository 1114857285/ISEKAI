#pragma once

namespace isekai::dawn {
    // Called before the campaign, save system, input capture and debug UI exist.
    enum class Exit { Begin, Quit, Unavailable };
    Exit Run();
}
