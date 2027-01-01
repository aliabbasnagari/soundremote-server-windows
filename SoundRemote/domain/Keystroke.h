#pragma once

#include <string>
#include <unordered_set>
#include <vector>

class Keystroke {
public:
    /// <summary>
    /// Creates a Keystroke.
    /// </summary>
    /// <param name="key">
	/// A virtual-key code. The code must be a value in the range 1 to 254.
	/// </param>
    /// <param name="mods">
	/// Bit field of <c>Keystroke::ModKey</c> values.
	/// </param>
    Keystroke(int key, int mods);

	/// <summary>
	/// Virtual-key code of the main key.
	/// </summary>
	int key() const;

	/// <summary>
	/// Virtual-key codes of the modifier keys, in the order to press them.
	/// </summary>
	std::vector<int> modKeys() const;

    std::wstring toString() const;

private:
	enum class ModKey {
		Win = 1,
		Ctrl = 1 << 1,
		Shift = 1 << 2,
		Alt = 1 << 3,
	};
	enum class ModKeyVk {
		Win = 0x5B,
		Ctrl = 0x11,
		Shift = 0x10,
		Alt = 0x12
	};

	std::wstring getVkCodeDescription(int vkCode) const;
	/// <summary>
	/// Name of a key that depends on the keyboard layout. Implemented per platform.
	/// </summary>
	static std::wstring layoutKeyName(int vkCode);

    const int key_;
	std::unordered_set<ModKeyVk> mods_;
};
