#include <cstdio>

#include <version.h>

#include "common/Util.h"
#include "portable/AudioCodec.h"
#include "portable/AudioError.h"
#include "portable/IAudioCaptureBackend.h"
#include "portable/IDeviceEnumerator.h"
#include "portable/IHttpFetcher.h"
#include "portable/IKeystrokeInjector.h"
#include "portable/IMessageBox.h"
#include "portable/IResampler.h"

int main() {
	std::printf("SoundRemote %s: non-Windows stub build. "
		"Cross-platform port in progress - see PHASES.md.\n",
		SOUNDERMOTE_VERSION_STRING);
	return 0;
}