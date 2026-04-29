static const wchar_t *do_arrow(char letter, int mods) {
	static wchar_t buf[16];
	if(!mods)
		swprintf(buf, L"\033[%c", letter);
	else
		swprintf(buf, L"\033[1;%d%c", mods+1, letter);
	return buf;
}

static const wchar_t *do_pfkey(char letter, int mods) {
	static wchar_t buf[16];
	if(!mods)
		swprintf(buf, L"\033O%c", letter);
	else
		swprintf(buf, L"\033[1;%d%c", mods+1, letter);
	return buf;
}

static const wchar_t *do_fkey(int number, int mods) {
	static wchar_t buf[16];
	if(!mods)
		swprintf(buf, L"\033[%d~", number);
	else
		swprintf(buf, L"\033[%d;%d~", number, mods+1);
	return buf;
}

const wchar_t * get_keyboard_string(int vk, int mods, wchar_t ch) {
	static wchar_t buf[2] = {ch, 0};
	switch(vk) {
		case VK_UP:     return do_arrow('A', mods);
		case VK_DOWN:   return do_arrow('B', mods);
		case VK_RIGHT:  return do_arrow('C', mods);
		case VK_LEFT:   return do_arrow('D', mods);
		case VK_CLEAR:  return do_arrow('E', mods);
		case VK_END:    return do_arrow('F', mods);
		case VK_HOME:   return do_arrow('H', mods);
		case VK_INSERT: return do_fkey(2, mods);
		case VK_DELETE: return do_fkey(3, mods);
		case VK_PRIOR:  return do_fkey(5, mods);
		case VK_NEXT:   return do_fkey(6, mods);
		case VK_BACK:   return "\177";
		case VK_TAB:    return (mods & 1 ? "\033[Z" : "\t");
		case VK_F1:  return do_pfkey('P', mods);
		case VK_F2:  return do_pfkey('Q', mods);
		case VK_F3:  return do_pfkey('R', mods);
		case VK_F4:  return do_pfkey('S', mods);
		case VK_F5:  return do_fkey(15, mods);
		case VK_F6:  return do_fkey(17, mods);
		case VK_F7:  return do_fkey(18, mods);
		case VK_F8:  return do_fkey(19, mods);
		case VK_F9:  return do_fkey(20, mods);
		case VK_F10: return do_fkey(21, mods);
		case VK_F11: return do_fkey(23, mods);
		case VK_F12: return do_fkey(24, mods);
		/* F13..24: 25 26 28 29  31 32 33 34  42 43 44 45? */
	}
	return buf;
}
