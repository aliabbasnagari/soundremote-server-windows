#include "../pch.h"
#include "portable/AudioFormat.h"
#include "portable/IAudioCaptureBackend.h"
#include "portable/IHttpFetcher.h"
#include "portable/IKeystrokeInjector.h"
#include "portable/IMessageBox.h"
#include "portable/IResampler.h"

namespace {
	TEST(HeaderTest, PortableInterfacesCompile) {
		EXPECT_TRUE(true);
	}
}