/*
 *      undo.h - a short history of moves, trashings and renames for Ctrl+Z
 *
 *      This program is free software; you can redistribute it and/or modify
 *      it under the terms of the GNU General Public License as published by
 *      the Free Software Foundation; either version 2 of the License, or
 *      (at your option) any later version.
 */

#ifndef __UNDO_H__
#define __UNDO_H__

#include <gtk/gtk.h>
#include <libfm/fm-gtk.h>

G_BEGIN_DECLS

/* Installs the watching of libfm's move and trash jobs (once). */
void fm_undo_init(void);

/* GFile* items that this program has just moved to the trash can itself. */
void fm_undo_record_trash(GList* gfiles);

/* Rename dialog for a file; the rename is remembered for undo. */
void fm_undo_rename(GtkWindow* parent, FmPath* path);

/* Take back the last remembered move, trashing or rename, or tell why not. */
void fm_undo_last(GtkWindow* parent);

G_END_DECLS

#endif /* __UNDO_H__ */
