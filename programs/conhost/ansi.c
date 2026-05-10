#include "conhost.h"

#include "wine/server.h"
#include "wine/debug.h"

WINE_DEFAULT_DEBUG_CHANNEL(console);

#define PARAM(i) (screen_buffer->vt_parse_state.csiparam[(i)].value)

static inline int clamp(int v, int min, int max) {
	if(v < min) return min;
	if(v > max) return max;
	return v;
}

static inline int clamp_add(int a, int b, int min, int max) {
	return clamp(a+b, min, max);
}

void dec_aligntest(struct screen_buffer *screen_buffer, RECT *update_rect) {
	struct cell E = {L'E', {COLOR_DEFAULT_FG, COLOR_DEFAULT_BG}};
	for(int i=0; i<screen_buffer->width*screen_buffer->height; i++)
		screen_buffer->data[i] = E;
	update_rect->top    = 0;
	update_rect->bottom = screen_buffer->height;
	update_rect->left    = 0;
	update_rect->right   = screen_buffer->width;
	screen_buffer->cursor_x = screen_buffer->cursor_y = 0;
}

void ansi_move(struct screen_buffer *screen_buffer, WCHAR ch) {
	int p1 = PARAM(0), p2 = PARAM(1);
	int top = screen_buffer->win.top;
	int bottom = screen_buffer->win.bottom;
	if(p1 <= 0) p1 = 1;
	if(p2 <= 0) p2 = 1;
	switch(ch) {
		case 'A': case 'F': screen_buffer->cursor_y = clamp_add(screen_buffer->cursor_y, -p1, top, bottom); break;
		case 'B': case 'E': screen_buffer->cursor_y = clamp_add(screen_buffer->cursor_y, p1, top, bottom); break;
		case 'C': screen_buffer->cursor_x = clamp_add(get_bounded_cursor_x(screen_buffer), p1, 0, screen_buffer->width); break;
		case 'D': screen_buffer->cursor_x = clamp_add(get_bounded_cursor_x(screen_buffer), -p1, 0, screen_buffer->width); break;
		case 'H': case 'f':
				  screen_buffer->cursor_y = clamp(top+p1-1, top, bottom);
				  screen_buffer->cursor_x = clamp(p2-1, 0, screen_buffer->width-1);
				  break;
		case 'G': case '`':
				  screen_buffer->cursor_x = clamp(p2-1, 0, screen_buffer->width-1);
				  break;
		case 'd':
				  screen_buffer->cursor_y = clamp(top+p1-1, top, bottom);
				  break;
		default: break;
	}
}



void sgrfunc(struct screen_buffer *screen_buffer, int f, int *ip) {
	int attr = screen_buffer->ext_attr.flags;
	int fg = screen_buffer->ext_attr.fg;
	int bg = screen_buffer->ext_attr.bg;
	switch(f) {
		case 0: attr = 0; fg = COLOR_DEFAULT_FG; bg = COLOR_DEFAULT_BG; break;
		case 1: attr |= VT_BOLD; break;
		case 2: attr |= VT_DIM; break;
		case 3: attr |= VT_ITALIC; break;
		case 4: attr |= VT_UNDERLINE; break;
		case 5: case 6: attr |= VT_UNDERLINE; break;
		case 7: attr |= VT_REVERSE; break;
		case 21: attr |= VT_UNDERLINE; break; /* double underline */
	   	case 53: attr |= VT_OVERLINE; break;
		case 22: attr &= ~(VT_BOLD | VT_DIM); break;
		case 23: attr &= ~VT_ITALIC; break;
	   	case 24: attr &= ~VT_UNDERLINE; break;
	   	case 55: attr &= ~VT_OVERLINE; break;
		case 27: attr &= ~VT_REVERSE; break;
		case 30: case 31: case 32: case 33: case 34: case 35: case 36: case 37:
				 fg = COLOR_INDEXED|(f-30); break;
		case 38: case 48:
				 {
					 /* TODO is there any way to make this code less messy */
					 struct vt_parse_state *parser = &screen_buffer->vt_parse_state;
					 int t;
					 if(parser->nparam - *ip - 1 < 1) { *ip = parser->nparam; return; }
					 t = parser->csiparam[++*ip].value;
					 if(t == 2) {
						 int r, g, b;
						 if(parser->nparam - *ip - 1 < 3) { *ip = parser->nparam; return; }
						 r = parser->csiparam[++*ip].value;
						 g = parser->csiparam[++*ip].value;
						 b = parser->csiparam[++*ip].value;
						 if(f == 48)
							 bg = ((b & 0xff) << 16) | ((g & 0xff) << 8) | (r & 0xff);
						 else
							 fg = ((b & 0xff) << 16) | ((g & 0xff) << 8) | (r & 0xff);
					 }
					 else if(t == 5) {
						 int i;
						 if(parser->nparam - *ip - 1 < 1) { *ip = parser->nparam; return; }
						 i = parser->csiparam[++*ip].value;
						 if(f == 48)
							 bg = COLOR_INDEXED|i;
						 else
							 fg = COLOR_INDEXED|i;
					 }
				 }
				 break;
		case 90: case 91: case 92: case 93: case 94: case 95: case 96: case 97:
				 fg = COLOR_INDEXED|(f-82); break;
		case 39:
				 fg = COLOR_DEFAULT_FG; break;
		case 40: case 41: case 42: case 43: case 44: case 45: case 46: case 47:
				 bg = COLOR_INDEXED|(f-40); break;
		case 100: case 101: case 102: case 103: case 104: case 105: case 106: case 107:
				 bg = COLOR_INDEXED|(f-92); break;
		case 49:
				 bg = COLOR_DEFAULT_BG; break;
		default:
				 FIXME("sgr (%d)\n", f); break;
	}
	screen_buffer->ext_attr.flags = attr;
	screen_buffer->ext_attr.fg = fg;
	screen_buffer->ext_attr.bg = bg;
}

void ansi_sgr(struct screen_buffer *screen_buffer) {
	if(screen_buffer->vt_parse_state.nparam == 0)
		sgrfunc(screen_buffer, 0, NULL);
	for(int i=0; i<screen_buffer->vt_parse_state.nparam; i++) {
		int f = PARAM(i);
		sgrfunc(screen_buffer, f, &i);
	}
}

void ansi_erase(struct screen_buffer *screen_buffer, WCHAR ch, RECT *update_rect) {
	struct condrv_fill_output_params param;
	int m = PARAM(0);
	param.ch = ' ';
	param.attr = ATTR_USE_CURRENT_COLORS; // ext_attr_to_legacy(screen_buffer->ext_attr, screen_buffer->color_map);
	param.mode = CHAR_INFO_MODE_TEXTATTR;
	if(ch == 'J') {
		int top = screen_buffer->win.top;
		int bottom = screen_buffer->win.bottom;
		int width = screen_buffer->width;
		int height = bottom - top + 1;
		int linear_cursor = screen_buffer->cursor_y * width + screen_buffer->cursor_x;
		param.wrap = 1;
		switch(m) {
			default: case 0:
				param.x = screen_buffer->cursor_x;
				param.y = screen_buffer->cursor_y;
				param.count = width * height - linear_cursor;
				break;
			case 1: 
				param.x = 0;
				param.y = top;
				param.count = linear_cursor + 1;
				break;
			case 2:
				param.x = 0;
				param.y = top;
				param.count = width * height;
				break;
			case 3:
				// TODO this wants to actually clear the *scrollback*, then move the visible screen to the top of the buffer
				return;
		}
	}
	if(ch == 'K') {
		param.wrap = 0;
		param.y = screen_buffer->cursor_y;
		switch(m) {
			default: case 0:
				param.x = screen_buffer->cursor_x;
				param.count = screen_buffer->width - screen_buffer->cursor_x;
				break;
			case 1:
				param.x = 0;
				param.count = screen_buffer->cursor_x + 1;
				break;
			case 2:
				param.x = 0;
				param.count = screen_buffer->width;
				break;
		}
	}
	if(ch == 'X') {
		param.x = screen_buffer->cursor_x;
		param.y = screen_buffer->cursor_y;
		param.count = m >= 0 ? m : 1;
		param.wrap = 0;
	}
	fill_output(screen_buffer, &param);
}

void decstbm(struct screen_buffer *screen_buffer) {
	screen_buffer->vt_scroll_region.top = PARAM(0);
	screen_buffer->vt_scroll_region.bottom = PARAM(1);
}

SMALL_RECT get_effective_scroll_region(struct screen_buffer *screen_buffer) {
	int top = screen_buffer->win.top;
	int bottom = screen_buffer->win.bottom;
	int left = 0;
	int right = screen_buffer->width - 1;
	if(screen_buffer->vt_scroll_region.top)
		top += screen_buffer->vt_scroll_region.top - 1;
	if(screen_buffer->vt_scroll_region.bottom)
		bottom = screen_buffer->vt_scroll_region.top + screen_buffer->vt_scroll_region.bottom - 1;
	return (SMALL_RECT) {left, top, right, bottom};
}

void ansi_insdel(struct screen_buffer *screen_buffer, WCHAR ch, RECT *update_rect) {
	struct condrv_scroll_params params;
	int x = screen_buffer->cursor_x;
	int y = screen_buffer->cursor_y;
	int n = PARAM(0);
	params.fill = (char_info_t){' ', ATTR_USE_CURRENT_COLORS};
	params.clip = get_effective_scroll_region(screen_buffer);
	if(n <= 0) n = 1;
	// x1 y1 x2 y2 xn yn
	switch(ch) {
		case '@':
			params.scroll = (SMALL_RECT){x, y, screen_buffer->width - 1, y};
			params.origin = (COORD){x + n, y};
			break;
		case 'P':
			params.scroll = (SMALL_RECT){x + n, y, screen_buffer->width - 1, y};
			params.origin = (COORD){x, y};
			break;
		case 'L':
			params.scroll = (SMALL_RECT){0, y, screen_buffer->width - 1, screen_buffer->height - 1};
			params.origin = (COORD){0, y + n};
			break;
		case 'M':
			params.scroll = (SMALL_RECT){0, y + n, screen_buffer->width - 1, screen_buffer->height - 1};
			params.origin = (COORD){0, y};
			break;
		default:
			return;
	}
	scroll_output(screen_buffer, &params);
}

void c0_execute(struct screen_buffer *screen_buffer, WCHAR ch, RECT *update_rect) {
	size_t j;
	switch (ch)
	{
		case '\b':
			screen_buffer->cursor_x = get_bounded_cursor_x( screen_buffer );
			if (screen_buffer->cursor_x) screen_buffer->cursor_x--;
			break;
		case '\t':
			j = min( screen_buffer->width - screen_buffer->cursor_x, 8 - (screen_buffer->cursor_x % 8) );
			if (!j) j = 8;
			while (j--) write_char( screen_buffer, ' ', update_rect, NULL );
			break;
		case '\n':
			if(!(screen_buffer->mode & DISABLE_NEWLINE_AUTO_RETURN))
				screen_buffer->cursor_x = 0;
			if (++screen_buffer->cursor_y == screen_buffer->height)
				new_line( screen_buffer, update_rect );
			else if (screen_buffer->mode & ENABLE_WRAP_AT_EOL_OUTPUT)
			{
				update_output( screen_buffer, update_rect );
				set_tty_cursor( screen_buffer->console, screen_buffer->cursor_x, screen_buffer->cursor_y );
			}
			break;
		case '\a':
			do_beep(screen_buffer->console);
			break;
		case '\r':
			screen_buffer->cursor_x = 0;
			break;
	}
}
