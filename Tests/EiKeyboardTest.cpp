#include "pch.h"

#include <memory>

#include <xkbcommon/xkbcommon.h>

#include "platform/linux/EiKeyboard.h"
#include "platform/linux/X11KeyMap.h"

namespace {
	class EiKeyboardLayoutTest : public testing::Test {
	protected:
		void load(const char* layouts) {
			xkb_rule_names names{};
			names.layout = layouts;
			keymap_.reset(xkb_keymap_new_from_names(context_.get(), &names,
				XKB_KEYMAP_COMPILE_NO_FLAGS));
			ASSERT_TRUE(keymap_);
		}

		unsigned int find(int vkCode, unsigned int activeLayout = 0) const {
			return EiKeyboard::findKeycode(keymap_.get(), activeLayout, *X11KeyMap::find(vkCode));
		}

		std::unique_ptr<xkb_context, decltype(&xkb_context_unref)> context_{
			xkb_context_new(XKB_CONTEXT_NO_FLAGS), &xkb_context_unref };
		std::unique_ptr<xkb_keymap, decltype(&xkb_keymap_unref)> keymap_{
			nullptr, &xkb_keymap_unref };
	};

	TEST_F(EiKeyboardLayoutTest, UsesTheActiveLayout) {
		load("us,de");
		EXPECT_EQ(find('Z', 0), 52u);
		EXPECT_EQ(find('Z', 1), 29u);
	}

	TEST_F(EiKeyboardLayoutTest, UsesAnotherLayoutIfTheActiveOneHasNoSuchSymbol) {
		load("ru,fr");
		EXPECT_EQ(find('A', 0), 24u);
	}

	TEST_F(EiKeyboardLayoutTest, UsesThePlaceOnUsKeyboardIfNoLayoutHasTheSymbol) {
		load("ru");
		EXPECT_EQ(find('C'), 54u);
	}

	TEST_F(EiKeyboardLayoutTest, FindsNumpadAndModifiers) {
		load("us");
		EXPECT_EQ(find(0x61), 87u);
		EXPECT_EQ(find(0x11), 37u);
		EXPECT_EQ(find(0x5B), 133u);
		EXPECT_EQ(find(0x90), 77u);
	}

	TEST_F(EiKeyboardLayoutTest, NoKeymap) {
		EXPECT_EQ(find('A'), 38u);
		EXPECT_EQ(find(0x70), 0u);
	}
}
