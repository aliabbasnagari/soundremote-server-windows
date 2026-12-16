#include <cstdio>

#include <version.h>

int main() {
	std::printf("SoundRemote %s: non-Windows stub build. "
		"Cross-platform port in progress - see PHASES.md.\n",
		SOUNDERMOTE_VERSION_STRING);
	return 0;
}