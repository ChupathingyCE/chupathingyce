/*
MUTATOR_FILES.H

The stock mutators' files (port/assets/mutators: each one's mutator.toml),
embedded by tools/embed_assets.py. port_mutators.c writes them into the data
root's stock_mutators folder at each scan, in place of what is there, and
plays them as they are here when they cannot be written.
*/

#ifndef MUTATOR_FILES_H
#define MUTATOR_FILES_H

/* an embedded file, by its path in port/assets/mutators ("big_head/mutator.toml") */
struct mutator_file_embedded
{
	const char *path;
	/* (32-bit words, as embed_assets.py writes every file: the bytes are the
	file's, size of them) */
	const unsigned int *data;
	unsigned int size;
};

extern const struct mutator_file_embedded mutator_files_embedded[];
extern const unsigned int mutator_files_embedded_count;

#endif
