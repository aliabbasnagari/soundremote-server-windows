#include "pch.h"
#include "common/Util.h"

#include "portable/IMessageBox.h"

namespace {
	struct VersionParams {
		std::string current;
		std::string latest;
		int expected;
	};

	class MockMessageBox : public IMessageBox {
	public:
		MOCK_METHOD(void, showError, (const std::wstring& text), (override));
		MOCK_METHOD(void, showInfo, (const std::wstring& text, const std::wstring& caption), (override));
	};

	TEST(UtilTest, RoutesMessagesThroughInjectedMessageBox) {
		MockMessageBox messageBox;
		Util::setMessageBox(&messageBox);

		::testing::InSequence sequence;
		EXPECT_CALL(messageBox, showError(std::wstring(L"error")));
		EXPECT_CALL(messageBox, showError(std::wstring(L"error-wide")));
		EXPECT_CALL(messageBox, showInfo(std::wstring(L"info"), std::wstring(L"caption")));

		Util::showError("error");
		Util::showErrorW(L"error-wide");
		Util::showInfo(L"info", L"caption");

		Util::setMessageBox(nullptr);
	}

	TEST(UtilTest, ConvertsBetweenWideAndUtf8) {
		// 1, 2, 3 and 4 byte characters, the last one is a surrogate pair in UTF-16
		const std::wstring wide = L"a\u00E9\u20AC\U0001F3A7";
		const std::string utf8 = "a\xC3\xA9\xE2\x82\xAC\xF0\x9F\x8E\xA7";

		EXPECT_EQ(Util::toUtf8(wide), utf8);
		EXPECT_EQ(Util::fromUtf8(utf8), wide);
		EXPECT_EQ(Util::toUtf8(L""), "");
		EXPECT_EQ(Util::fromUtf8(""), L"");
	}

	TEST(UtilTest, ReplacesInvalidUtf8) {
		// Stray continuation byte, truncated character, overlong encoding, surrogate
		EXPECT_EQ(Util::fromUtf8("a\x80" "b"), L"a\uFFFD" L"b");
		EXPECT_EQ(Util::fromUtf8("\xE2\x82"), L"\uFFFD\uFFFD");
		EXPECT_EQ(Util::fromUtf8("\xC0\xAF"), L"\uFFFD\uFFFD");
		EXPECT_EQ(Util::fromUtf8("\xED\xA0\x80"), L"\uFFFD\uFFFD\uFFFD");
	}

	class IsNewerVersion : public testing::TestWithParam<VersionParams> {
	public:	
		void SetUp() override { params = GetParam(); }
	protected:
		VersionParams params;
	};

	TEST_P(IsNewerVersion, ComparesVersionsCorrectly) { 
		const int actual = Util::isNewerVersion(params.current, params.latest);
		if (params.expected < 0) {
			// Check that actual is negative, not for an exact match to the params.expected
			EXPECT_TRUE(actual < 0);
		} else {
			EXPECT_EQ(params.expected, actual);
		}
	}

	INSTANTIATE_TEST_SUITE_P(Util, IsNewerVersion, ::testing::Values<VersionParams>(
		// not newer
		VersionParams{ { "1.0.0.0" }, { "1.0.0.0" }, 0 },
		VersionParams{ { "0.2.0.0" }, { "v0.2.0" }, 0 },
		VersionParams{ { "v1.0.8.0" }, { "1.0.8.0" }, 0 },
		VersionParams{ { "0.2.3.0" }, { "Prefix 0.2.3.0" }, 0 },
		VersionParams{ { "1.2.3.4" }, { "1.2.3.4-rc1" }, 0 },
		VersionParams{ { "1.1.0.100" }, { "1.0.99" }, 0 },
		VersionParams{ { "58.2.0.0" }, { "0x58.2.0.0" }, 0 },
		// newer
		VersionParams{ { "0.4.1.0" }, { "0.5.0" }, 1 },
		VersionParams{ { "v0.0.3" }, { "0.0.3.0" }, 1 },
		VersionParams{ { "1.2.3.4-alpha" }, { "1.2.3.4" }, 1 },
		VersionParams{ { "1.2.3" }, { "1.2.3.0-alpha" }, 1 },
		VersionParams{ { "0.0.4.9" }, { "0.0.4.10" }, 1 },
		// invalid
		VersionParams{ { "1.2.3.4" }, { "1.2" }, -1 },
		VersionParams{ { "1.2" }, { "1.2.0" }, -1 },
		VersionParams{ { "0.2.0.0" }, { "1.2..0.0" }, -1 },
		VersionParams{ { "1.a.0.0" }, { "1.2.0.0" }, -1 }
	));
}
