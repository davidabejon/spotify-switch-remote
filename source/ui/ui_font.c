/* Every script the console has a font for: citro2d.h picks, per run, the
 * first shared font with the character, so here the text is only composed. */
#include "ui_font.h"

#include "text_compose.h"

#include <stdlib.h>
#include <string.h>

void ui_font_start(void) {}
void ui_font_wait(void) {}
void ui_font_exit(void) {}

void ui_parse(C2D_Text *text, C2D_TextBuf buf, const char *string)
{
	if (!string)
		string = "";
	/* Composing never needs more than 3 bytes per input byte (a stray
	 * byte becomes U+FFFD). */
	size_t size = strlen(string) * 3 + 1;
	char local[512];
	char *composed = size <= sizeof(local) ? local : malloc(size);
	if (!composed) {
		C2D_TextParse(text, buf, string);
		return;
	}
	text_compose(string, composed, size);
	C2D_TextParse(text, buf, composed);
	if (composed != local)
		free(composed);
}
