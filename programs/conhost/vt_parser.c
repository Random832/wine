#include <stdbool.h>

#include "conhost.h"

#include "wine/server.h"
#include "wine/debug.h"

#define STATE_NONE 0
#define STATE_ESC 1
#define STATE_CSI 2
#define STATE_OSC 3
#define STATE_DCS 4
#define STATE_APC_PM_SOS 5

inline void vt_parser_reset(struct vt_parse_state *parser) {
    /* called whenever enabling or disabling vt processing
     * or whenever entering the ground state */
	*parser = (struct vt_parse_state){0};
}

extern void csi_dispatch(struct screen_buffer *screen_buffer, WCHAR ch, RECT *update_rect);
extern void esc_dispatch(struct screen_buffer *screen_buffer, WCHAR ch, RECT *update_rect);
extern void c0_execute(struct screen_buffer *screen_buffer, WCHAR ch, RECT *update_rect);
extern void c1_execute(struct screen_buffer *screen_buffer, WCHAR ch, RECT *update_rect);

static inline bool is_intermediate(WCHAR ch) {
	return ch >= 0x20 && ch <= 0x2F;
}

static inline void collect_intermediate(struct vt_parse_state *parser, WCHAR ch) {
	if(parser->intermediate != 0)
		parser->intermediate = '\xFF';
	else
		parser->intermediate = ch;
}

static inline void collect_csiprivate(struct vt_parse_state *parser, WCHAR ch) {
	if(parser->csiprivate != 0)
		parser->csiprivate = '\xFF';
	else
		parser->csiprivate = ch;
}

static void collect_csiparam(struct vt_parse_state *parser, WCHAR ch) {
	if(parser->ignore || parser->intermediate) {
		parser->ignore = true;
		return;
	}
	if(ch == ';' || ch == ':')
	{
		if(parser->nparam < VT_MAX_CSI_PARAMS) {
			parser->nparam += 1;
			parser->csiparam[parser->nparam-1].value = 0;
			parser->csiparam[parser->nparam-1].is_subparam = (ch == ':');
		} else {
			parser->ignore = true;
		}
	}
	else
	{
		/* the character is a digit */
		int current_param;
		unsigned int value;

		if(parser->nparam == 0)
		{
			parser->nparam = 1;
			parser->csiparam[0].value  = 0;
			parser->csiparam[0].is_subparam = 0;
		}

		current_param = parser->nparam - 1;
		value = parser->csiparam[current_param].value;
		value = value * 10 + (ch - '0');
		if(value > VT_MAX_CSI_PARAM_VAL)
			value = VT_MAX_CSI_PARAM_VAL;
		parser->csiparam[current_param].value = value;
	}
}

void esc_dispatch(struct screen_buffer *screen_buffer, WCHAR ch, RECT *update_rect) {
	if(screen_buffer->vt_parse_state.intermediate == '#' && ch == '8')
		dec_aligntest(screen_buffer, update_rect);
}

void csi_dispatch(struct screen_buffer *screen_buffer, WCHAR ch, RECT *update_rect) {
	switch(ch) {
		case 'A': case 'B': case 'C': case 'D': case 'E': case 'F': case 'G': case 'H':
		case 'd': case 'f': case '`':
			ansi_move(screen_buffer, ch);
			break;
		case 'J': case 'K': case 'X':
			ansi_erase(screen_buffer, ch, update_rect);
			break;
		case '@': case 'P': case 'L': case 'M':
			ansi_insdel(screen_buffer, ch, update_rect);
			break;
		case 'm':
			ansi_sgr(screen_buffer);
			break;
		default:
			// TODO print more usefully?
			//FIXME("CSI ... %lc\n", ch);
			break;
	}
}

int handle_char_vt_output( struct screen_buffer *screen_buffer, WCHAR ch, RECT *update_rect) {
	struct vt_parse_state *parser = &screen_buffer->vt_parse_state;
    /* 'anywhere' transitions */
    if(ch == 0x18 || ch == 0x1a || ch == 0x1b || (ch >= 0x80 && ch <= 0x9f)) {
        /* TODO handle leaving OSC */
        switch(ch) {
            case 0x18:
            case 0x1a: vt_parser_reset(parser); parser->state = STATE_NONE; break;
            case 0x1b: vt_parser_reset(parser); parser->state = STATE_ESC; break;
            case 0x90: /* DCS */
					   vt_parser_reset(parser); 
					   parser->state = STATE_DCS;
					   break;
            case 0x98: /* SOS */
            case 0x9e: /* PM */
            case 0x9f: /* APC */
					   vt_parser_reset(parser); 
					   parser->state = STATE_APC_PM_SOS;
					   break;
            case 0x9b: vt_parser_reset(parser); parser->state = STATE_CSI; break;
            case 0x9d: vt_parser_reset(parser); parser->state = STATE_OSC; break;
            default: vt_parser_reset(parser); parser->state = STATE_NONE; break;
        }
        /* TODO execute C1 functions */
        return 1;
    }
	if(parser->state == STATE_NONE) {
		if(ch == 0x7f) return 1;
		if(ch < 0x20) {
			c0_execute(screen_buffer, ch, update_rect);
			return 1;
		}
	}
    if(parser->state == STATE_ESC) {
		if(ch == 0x7f) return 1;
		if(ch < 0x20) {
			c0_execute(screen_buffer, ch, update_rect);
			return 1;
		}
		if(screen_buffer->vt_parse_state.intermediate == 0) {
			/* allow C1 functions that execute or state transition */
			switch(ch) {
				case '[': parser->state = STATE_CSI; return 1;
				case ']': parser->state = STATE_OSC; return 1;
				case 'P': 
				case 'X': 
				case '_': 
				case '^': parser->state = STATE_APC_PM_SOS; return 1;
			}
		}
		if(ch >= 0x20 && ch <= 0x2F)
			collect_intermediate(parser, ch);
		else if(ch >= 0x30 && ch <= 0x7E) {
			esc_dispatch(screen_buffer, ch, update_rect);
			vt_parser_reset(parser);
			parser->state = STATE_NONE;
		}
        return 1;
    }
	if(parser->state == STATE_CSI) {
		if(ch >= '@' && ch <= '~') {
			parser->state = STATE_NONE;
			if(!parser->ignore) {
				csi_dispatch(screen_buffer, ch, update_rect);
			}
			vt_parser_reset(parser);
		} else {
			if(ch >= '<' && ch <= '?') {
				collect_csiprivate(parser, ch);
			} else if((ch >= '0' && ch <= '9') || ch == ':' || ch == ';') {
				collect_csiparam(parser, ch);
			} else if(is_intermediate(ch)) {
				collect_intermediate(parser, ch);
			}
		}
		return 1;
	}
	if(parser->state == STATE_OSC || parser->state == STATE_DCS || parser->state == STATE_APC_PM_SOS) {
		switch(ch) {
			case 0x1b: 
				parser->state = STATE_ESC;
				break;
			case 0x07: /* BEL; used as string terminator by older apps. */
			case 0x9c: /* ST */
				parser->state = STATE_NONE;
				break;
			default:
				/* TODO accumulate parameter */
		}
		/* TODO execute */
		return 1;
	}
	return 0;
}
