// Evidence reference only. Uses the actual authored cue bank, never a source
// for the captured soundtrack. No game, device, or simulation is opened.
#include "../../CompanionFollowupFeedback.h"
#include <cstdio>
#include <cstdlib>
#include <fcntl.h>
#include <io.h>

int main(int argc, char** argv) {
	using namespace isekai::companion::feedback;
	if (argc != 2 || argv[1][0] < '1' || argv[1][0] > '6' || argv[1][1]) return 2;
	const auto wave = MakeCueWave(static_cast<Cue>(std::atoi(argv[1])));
	if (!wave.samples || _setmode(_fileno(stdout), _O_BINARY) == -1) return 3;
	return std::fwrite(wave.bytes.data(), 1, Wave::kHeader + 2u*wave.samples, stdout) == Wave::kHeader + 2u*wave.samples ? 0 : 4;
}
