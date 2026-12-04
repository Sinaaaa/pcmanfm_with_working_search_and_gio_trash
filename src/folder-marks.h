/*
 *      folder-marks.h: colored marks for folders (View > Marking of the selected file)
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

#include <glib.h>
#include <libfm/fm-gtk.h>

G_BEGIN_DECLS

/* A color is a guint 0x01RRGGBB; 0 means "no color / not marked". The 0x01 in
 * the top byte only makes a black mark (0x01000000) different from none.
 *
 * The palette offered in the menu is the table at the top of folder-marks.c. */
int fm_folder_marks_n_colors(void);
guint fm_folder_marks_color(int idx);   /* palette entry idx, 0 if out of range */

/* Marks are loaded from <profile dir>/marks.conf on first use and
 * saved there on every change. Changing a mark emits "changed::folder_marks"
 * on the FmConfig so that every file view redraws its labels. */
gboolean fm_folder_marks_is_empty(void);
guint fm_folder_marks_get(FmPath* path);                /* 0 if the folder is not marked */
void fm_folder_marks_set(FmPath* path, guint color);    /* color 0 removes the mark */
/* the same for every file and folder in @files; saves and notifies once */
void fm_folder_marks_set_files(FmFileInfoList* files, guint color);

/* marks.conf itself (new reference), created if it does not exist yet */
FmPath* fm_folder_marks_get_file_path(void);

/* remove the marks of files and folders that no longer exist; returns how many */
int fm_folder_marks_scrub(int* n_checked);

G_END_DECLS

#endif
