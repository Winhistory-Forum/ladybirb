#!/usr/bin/env python3
"""Compute the keep/remove lists for trimming icudt78l.dat.

Usage: make_trimlist.py <items.txt> <out_keep.txt> <out_remove.txt> [--mode A|B|C]
"""
import re, sys

def classify(name, mode):
    """Return True if the item should be KEPT."""
    # --- everything under a tree directory ---
    if '/' in name:
        tree = name.split('/')[0]
        base = name.split('/')[-1]
        if tree == 'brkitr':
            # dictionaries are CJK/Khmer/Burmese/Lao/Thai segmentation dictionaries
            if base.endswith('.dict'):
                return False
            # CJK line-breaking variants
            if '_cj' in base or base.endswith('_cj.brk'):
                return False
            return True
        if tree == 'translit':
            if mode == 'C':
                # only the Halfwidth-Fullwidth transliterator is used (text-transform: full-width)
                return False
            return True
        if tree == 'coll':
            if base == 'ucadata.icu':
                return True
        if tree == 'curr':
            if base == 'supplementalData.res':
                return True                 # currency meta-data (fraction digits): needed by ICU NumberFormat/MeasureFormat
        if tree in ('lang', 'region', 'curr', 'unit', 'zone', 'coll', 'rbnf'):
            if base in ('root.res', 'res_index.res', 'pool.res'):
                return True
            if re.match(r'^(en|de)(_[A-Za-z0-9]+)*\.res$', base):
                return True
            return False
        return False
    # --- root-level items ---
    if name.endswith('.cnv'):
        return False                                 # legacy charset converters (Ladybird has its own tables)
    if name.endswith('.res'):
        if name == 'root.res':
            return True
        if name == 'res_index.res':
            return True                     # root locale index: drives Locale::getAvailableLocales/is_locale_available
        if re.match(r'^[a-z]{2,3}(_[A-Za-z0-9]+)*\.res$', name):
            return bool(re.match(r'^(en|de)(_[A-Za-z0-9]+)*\.res$', name))
        return True                                  # supplementalData, zoneinfo64, pool, res_index, ...
    if name == 'unames.icu' and mode in ('B', 'C'):
        return False
    if name.endswith('.spp') and mode in ('B', 'C'):
        return False
    return True                                      # uprops/ucase/ubidi/... nrm, cfu, cnvalias

def main():
    items_file, keep_out, remove_out = sys.argv[1:4]
    mode = 'A'
    for a in sys.argv[4:]:
        if a.startswith('--mode='):
            mode = a.split('=', 1)[1]
    items = [l.strip() for l in open(items_file) if l.strip()]
    keep = [i for i in items if classify(i, mode)]
    remove = [i for i in items if not classify(i, mode)]
    open(keep_out, 'w').write('\n'.join(keep) + '\n')
    open(remove_out, 'w').write('\n'.join(remove) + '\n')
    print(f'mode {mode}: total {len(items)} items, keep {len(keep)}, remove {len(remove)}')

if __name__ == '__main__':
    main()
