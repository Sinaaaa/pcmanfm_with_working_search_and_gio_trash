/*
 *      folder-marks.c: colored marks for folders (View > Folder Marks)
 *
 *      A marked folder gets the color of its mark on its text label in the
 *      file view (see name_trunc_data_func() in tab-page.c). The marks are
 *      kept per configuration profile in <profile dir>/folder-marks.conf,
 *      one line per mark:
 *
 *          <color id> TAB <URI of the folder>
 *
 *      The color is stored by its id ("pink", "mint", ...) and not by its
 *      position, so the palette below can be reordered later without
 *      changing what is saved.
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

#ifdef HAVE_CONFIG_H
# include <config.h>
#endif

#include "folder-marks.h"

#include <glib/gi18n.h>
#include <glib/gstdio.h>
#include <string.h>

#include "pcmanfm.h" /* pcmanfm_get_profile_dir() */

typedef struct
{
    const char* id;     /* what is saved in the file */
    const char* label;  /* menu text */
    const char* pastel; /* swatch, and label on a dark view */
    const char* deep;   /* label on a light view: same hue, readable */
} MarkColor;

/* hues spread over the whole wheel */
static const MarkColor mark_colors[FM_FOLDER_MARK_COUNT] =
{
    { "pink",     N_("Pink"),     "#F7A8C8", "#C2447F" },
    { "peach",    N_("Peach"),    "#FFB58F", "#C0602A" },
    { "butter",   N_("Butter"),   "#F6DE7E", "#957500" },
    { "mint",     N_("Mint"),     "#A8E6B8", "#2F8A55" },
    { "aqua",     N_("Aqua"),     "#8EDDD8", "#1B8A88" },
    { "sky",      N_("Sky"),      "#9ECBF7", "#2F6DB5" },
    { "lavender", N_("Lavender"), "#C4B4F2", "#6A4CB5" },
    { "lilac",    N_("Lilac"),    "#E6B3EA", "#A245AE" },
};

/* FmPath* (own reference) -> GINT_TO_POINTER(color index + 1) */
static GHashTable* marks = NULL;

const char* fm_folder_mark_label(int idx)
{
    if (idx < 0 || idx >= FM_FOLDER_MARK_COUNT)
        return "";
    return _(mark_colors[idx].label);
}

static int mark_index_for_id(const char* id)
{
    int i;

    for (i = 0; i < FM_FOLDER_MARK_COUNT; i++)
        if (strcmp(mark_colors[i].id, id) == 0)
            return i;
    return -1;
}

static char* marks_file_name(gboolean create_dir)
{
    char* dir = pcmanfm_get_profile_dir(create_dir);
    char* file = g_build_filename(dir, "folder-marks.conf", NULL);

    g_free(dir);
    return file;
}

static void marks_load(void)
{
    char *file, *contents = NULL;

    if (marks)
        return;
    marks = g_hash_table_new_full((GHashFunc)fm_path_hash, (GEqualFunc)fm_path_equal,
                                  (GDestroyNotify)fm_path_unref, NULL);
    file = marks_file_name(FALSE);
    if (g_file_get_contents(file, &contents, NULL, NULL))
    {
        char** lines = g_strsplit(contents, "\n", -1);
        char** line;

        for (line = lines; *line; line++)
        {
            char* tab = strchr(*line, '\t');
            int idx;
            FmPath* path;

            if (!tab) /* empty line, comment or garbage */
                continue;
            *tab = '\0';
            idx = mark_index_for_id(g_strstrip(*line));
            if (idx < 0) /* unknown color: skip, a newer version may have written it */
                continue;
            path = fm_path_new_for_uri(g_strstrip(tab + 1));
            if (path) /* the table owns the reference now */
                g_hash_table_replace(marks, path, GINT_TO_POINTER(idx + 1));
        }
        g_strfreev(lines);
        g_free(contents);
    }
    g_free(file);
}

static void marks_save(void)
{
    GString* out = g_string_new("# PCManFM folder marks: <color> TAB <folder URI>\n");
    GHashTableIter it;
    gpointer key, value;
    char* dir;
    char* file;

    g_hash_table_iter_init(&it, marks);
    while (g_hash_table_iter_next(&it, &key, &value))
    {
        int idx = GPOINTER_TO_INT(value) - 1;
        char* uri = fm_path_to_uri((FmPath*)key); /* percent-escaped: no TAB or newline in it */

        if (idx >= 0 && idx < FM_FOLDER_MARK_COUNT)
            g_string_append_printf(out, "%s\t%s\n", mark_colors[idx].id, uri);
        g_free(uri);
    }
    dir = pcmanfm_get_profile_dir(TRUE); /* creates the profile dir if needed */
    g_free(dir);
    file = marks_file_name(FALSE);
    if (!g_file_set_contents(file, out->str, out->len, NULL))
        g_warning("folder marks: could not save %s", file);
    g_free(file);
    g_string_free(out, TRUE);
}

gboolean fm_folder_marks_is_empty(void)
{
    marks_load();
    return g_hash_table_size(marks) == 0;
}

int fm_folder_marks_get(FmPath* path)
{
    gpointer value;

    marks_load();
    if (!path || g_hash_table_size(marks) == 0)
        return -1;
    value = g_hash_table_lookup(marks, path);
    return value ? GPOINTER_TO_INT(value) - 1 : -1;
}

void fm_folder_marks_set(FmPath* path, int idx)
{
    marks_load();
    if (!path)
        return;
    if (idx >= 0 && idx < FM_FOLDER_MARK_COUNT)
        g_hash_table_replace(marks, fm_path_ref(path), GINT_TO_POINTER(idx + 1));
    else if (!g_hash_table_remove(marks, path))
        return; /* it was not marked, nothing changed */
    marks_save();
    /* every tab page listens to this and redraws its labels */
    fm_config_emit_changed(fm_config, "folder_marks");
}

#if GTK_CHECK_VERSION(3, 0, 0)

gboolean fm_folder_mark_get_rgba(int idx, gboolean dark_bg, GdkRGBA* rgba)
{
    if (idx < 0 || idx >= FM_FOLDER_MARK_COUNT)
        return FALSE;
    return gdk_rgba_parse(rgba, dark_bg ? mark_colors[idx].pastel : mark_colors[idx].deep);
}

GdkPixbuf* fm_folder_mark_swatch(int idx, int size)
{
    cairo_surface_t* surface;
    cairo_t* cr;
    GdkRGBA fill, edge;
    GdkPixbuf* pixbuf;
    double x = 1.5, w = size - 3, r = 3.5;

    if (idx < 0 || idx >= FM_FOLDER_MARK_COUNT
        || !gdk_rgba_parse(&fill, mark_colors[idx].pastel)
        || !gdk_rgba_parse(&edge, mark_colors[idx].deep))
        return NULL;
    surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, size, size);
    cr = cairo_create(surface);
    /* rounded square */
    cairo_new_sub_path(cr);
    cairo_arc(cr, x + w - r, x + r,     r, -G_PI / 2, 0);
    cairo_arc(cr, x + w - r, x + w - r, r, 0,          G_PI / 2);
    cairo_arc(cr, x + r,     x + w - r, r, G_PI / 2,   G_PI);
    cairo_arc(cr, x + r,     x + r,     r, G_PI,       3 * G_PI / 2);
    cairo_close_path(cr);
    cairo_set_source_rgba(cr, fill.red, fill.green, fill.blue, 1.0);
    cairo_fill_preserve(cr);
    cairo_set_source_rgba(cr, edge.red, edge.green, edge.blue, 0.55); /* thin outline: pale colors stay visible */
    cairo_set_line_width(cr, 1.0);
    cairo_stroke(cr);
    cairo_destroy(cr);
    pixbuf = gdk_pixbuf_get_from_surface(surface, 0, 0, size, size);
    cairo_surface_destroy(surface);
    return pixbuf;
}

#endif
