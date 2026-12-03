/*
 *      folder-marks.h: colored marks for folders (View > Folder Marks)
 *
 *      This program is free software; you can redistribute it and/or modify
 *      it under the terms of the GNU General Public License as published by
 *      the Free Software Foundation; either version 2 of the License, or
 *      (at your option) any later version.
 *
 *      This program is distributed in the hope that it will be useful,
 *      but WITHOUT ANY WARRANTY; without even the implied warranty of
 *      MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *      GNU General Public License for more details.
 *
 *      You should have received a copy of the GNU General Public License
 *      along with this program; if not, write to the Free Software
 *      Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston,
 *      MA 02110-1301, USA.
 */

#ifndef __FOLDER_MARKS_H__
#define __FOLDER_MARKS_H__

#include <gtk/gtk.h>
#include <libfm/fm-gtk.h>

G_BEGIN_DECLS

/* number of colors in the palette; a mark is an index 0..COUNT-1, -1 = none */
#define FM_FOLDER_MARK_COUNT 8

/* translated name of a color ("Pink", "Mint", ...) */
const char* fm_folder_mark_label(int idx);

/* Marks are loaded from <profile dir>/folder-marks.conf on first use and
 * saved there on every change. Changing a mark emits "changed::folder_marks"
 * on the FmConfig so that every file view redraws its labels. */
gboolean fm_folder_marks_is_empty(void);
int fm_folder_marks_get(FmPath* path);              /* -1 if the folder is not marked */
void fm_folder_marks_set(FmPath* path, int idx);    /* idx -1 removes the mark */

#if GTK_CHECK_VERSION(3, 0, 0)
/* Text color of a mark. The palette is pastel; on a light view background
 * a deeper tone of the same hue is returned so the label stays readable. */
gboolean fm_folder_mark_get_rgba(int idx, gboolean dark_bg, GdkRGBA* rgba);

/* small rounded color swatch for the menu, a new reference (or NULL) */
GdkPixbuf* fm_folder_mark_swatch(int idx, int size);
#endif

G_END_DECLS

#endif
