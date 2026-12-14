<?php
// The bad-word filter of the chat: listed words are replaced by stars (same length). Case and accents are ignored
// ("Kut", "KÛT"). By default only whole words match, so "class" is not touched by a word like "ass"; a setting makes
// the words match inside other words too. This is a best-effort filter: it cannot stop every way of spelling a word.

namespace Eter\Radio;

if (!defined('ABSPATH')) {
    exit;
}

class Chat_Filter
{
    // The words from the settings box: one per line (commas and semicolons also separate), folded, without doubles.
    public static function words($text)
    {
        $out = [];
        foreach (preg_split('/[\r\n,;]+/', (string) $text, -1, PREG_SPLIT_NO_EMPTY) as $w) {
            $w = implode('', self::fold_chars(trim($w))[1]);
            if ($w !== '') {
                $out[$w] = true;
            }
        }
        return array_keys($out);
    }

    // One character folded to lower case without accent, if that stays one character (é → e, ő → o; ß stays ß).
    private static function fold_char($c)
    {
        $a = remove_accents($c);
        if (strlen($a) === 1) {
            return strtolower($a);
        }
        return function_exists('mb_strtolower') ? mb_strtolower($c, 'UTF-8') : strtolower($c);
    }

    // [original characters, folded characters]: the same number of characters in both, so positions carry over.
    private static function fold_chars($text)
    {
        $chars = preg_split('//u', (string) $text, -1, PREG_SPLIT_NO_EMPTY);
        $chars = $chars ? $chars : [];
        $folded = [];
        foreach ($chars as $c) {
            $folded[] = self::fold_char($c);
        }
        return [$chars, $folded];
    }

    private static function pattern($word, $inside)
    {
        $core = preg_quote($word, '/');
        return $inside ? '/' . $core . '/u' : '/(?<![\p{L}\p{N}])' . $core . '(?![\p{L}\p{N}])/u';
    }

    // Replaces the listed words by stars. Returns [text, changed].
    public static function mask($text, array $words, $inside = false)
    {
        $text = (string) $text;
        if ($text === '' || !$words) {
            return [$text, false];
        }
        list($chars, $folded) = self::fold_chars($text);
        $norm = implode('', $folded);
        $hit = [];
        foreach ($words as $w) {
            if (!preg_match_all(self::pattern($w, $inside), $norm, $m, PREG_OFFSET_CAPTURE)) {
                continue;
            }
            foreach ($m[0] as $found) {
                $start = mb_strlen(substr($norm, 0, $found[1]), 'UTF-8');
                $len = mb_strlen($found[0], 'UTF-8');
                for ($i = $start; $i < $start + $len; $i++) {
                    $hit[$i] = true;
                }
            }
        }
        if (!$hit) {
            return [$text, false];
        }
        foreach ($hit as $i => $_) {
            $chars[$i] = '*';
        }
        return [implode('', $chars), true];
    }

    // Does the text contain a listed word (used for names, which are refused rather than starred)?
    public static function contains($text, array $words, $inside = true)
    {
        return self::mask($text, $words, $inside)[1];
    }
}
