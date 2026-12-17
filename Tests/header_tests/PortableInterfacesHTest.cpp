#include "../pch.h"
#include "portable/AudioCodec.h"
#include "portable/AudioError.h"
#include "portable/AudioFormat.h"
#include "portable/IAudioCaptureBackend.h"
#include "portable/IDeviceEnumerator.h"
#include "portable/IHttpFetcher.h"
#include "portable/IKeystrokeInjector.h"
#include "portable/IMessageBox.h"
#include "portable/IResampler.h"

namespace {
	TEST(HeaderTest, PortableInterfacesCompile) {
		EXPECT_TRUE(true);
	}
}