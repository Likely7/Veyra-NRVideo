"""Exact native grammar expansion for offline semantic catalog compilation.

This is never an acoustic recognizer. It is used only for source utterances
whose audio IDs are already in the police library. Every alternative tree is
returned so the compiler can keep their common facts rather than guess one.
"""
from collections import defaultdict
from dataclasses import dataclass
from functools import lru_cache
import re


def words(text):
    # Ignore punctuation/case only. Keep negation, contractions, all numbers,
    # tense and word order; no stemming, fuzzy matching or stop-word removal.
    return tuple(re.findall(r"[^\W_]+(?:'[^\W_]+)*", str(text).casefold().replace('’', "'")))


@dataclass(frozen=True)
class Expansion:
    grammar: str
    rule_hash: str
    rule_name: str
    line: int
    start: int
    end: int
    children: tuple


class MatchLimit(ValueError):
    pass


class NativeGrammar:
    def __init__(self, source, translations=()):
        self.rules = {}
        self.patterns = {}
        self.templates = {}
        self.roots = defaultdict(list)
        self.lookup = set()
        self.translation = defaultdict(set)
        for row in translations:
            _, grammar, name, _, en, zh = row
            if zh:
                self.translation[grammar, name, words(en)].add(zh)
        for grammar in source['grammars']:
            entry = grammar['entry_id']
            root_names = {name.casefold() for name in grammar.get('root_events', [])}
            for rule in grammar['rules']:
                name, key = rule['name'], rule['key_hash']
                self.rules[entry, name] = rule
                if rule['is_lookup_table']:
                    self.lookup.add((entry, key))
                if name.casefold() in root_names:
                    self.roots[entry].append(name)
                for index, line in enumerate(rule['lines']):
                    self.templates[entry, name, index] = line
                    pattern = []
                    for part in line['parts']:
                        if part['kind'] == 'literal':
                            pattern.extend(('literal', t) for t in words(part['text']))
                        else:
                            pattern.append(('slot', part['slot_name']))
                    self.patterns[entry, name, index] = tuple(pattern)

    def match(self, text, *, max_trees=256):
        utterance = words(text)
        if not utterance:
            return ()

        @lru_cache(maxsize=None)
        def parse(entry, name, start, depth):
            if depth > 14 or start >= len(utterance):
                return ()
            rule = self.rules.get((entry, name))
            if rule is None:
                return ()
            results = []
            for index, _ in enumerate(rule['lines']):
                pattern = self.patterns[entry, name, index]
                if pattern and pattern[0][0] == 'literal' and pattern[0][1] != utterance[start]:
                    continue
                states = [(start, ())]
                for kind, value in pattern:
                    following = []
                    for pos, children in states:
                        if pos >= len(utterance):
                            continue
                        if kind == 'literal':
                            if utterance[pos] == value:
                                following.append((pos+1, children))
                        else:
                            for child in parse(entry, value, pos, depth+1):
                                following.append((child.end, children+(child,)))
                    states = following
                    if len(states) > 4096:
                        raise MatchLimit('Too many exact native alternatives')
                    if not states:
                        break
                results.extend(Expansion(entry, rule['key_hash'], name, index, start, end, children)
                               for end, children in states)
            return tuple(dict.fromkeys(results))

        result = []
        for entry, names in self.roots.items():
            for name in names:
                result.extend(tree for tree in parse(entry, name, 0, 0) if tree.end == len(utterance))
                if len(result) > max_trees:
                    raise MatchLimit('Too many complete native alternatives')
        return tuple(dict.fromkeys(result))

    def parameters(self, tree, text):
        utterance = words(text)

        def render(node):
            children = iter(node.children)
            return ''.join(part['text'] if part['kind'] == 'literal' else render(next(children))
                for part in self.templates[node.grammar, node.rule_name, node.line]['parts'])

        def item(node):
            value_words = utterance[node.start:node.end]
            values = self.translation.get((node.grammar, node.rule_name, value_words), set())
            value = dict(slot_name=node.rule_name, native_slot_hash=node.rule_hash,
                value_en=render(node), value_zh=next(iter(values)) if len(values) == 1 else '',
                value_basis='exact_resource_text_native_grammar_match',
                children=[item(child) for child in node.children])
            return value

        return [item(node) for node in tree.children]

    def template_keys(self, tree):
        values = []
        def visit(node):
            if (node.grammar, node.rule_hash) not in self.lookup:
                values.append((node.grammar, node.rule_hash, node.line))
            for child in node.children:
                visit(child)
        visit(tree)
        return values
