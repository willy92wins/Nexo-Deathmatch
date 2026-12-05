#!/usr/bin/env python3
"""Offline behavior reference for NexoDM_Scoreboard. Not an engine test."""

import unittest

class Data:
    __slots__ = ("name","kills","assists","deaths","points","isMe")
    def __init__(self, name, kills, assists, deaths, points, isMe):
        self.name = name; self.kills = kills; self.assists = assists
        self.deaths = deaths; self.points = points; self.isMe = isMe
    def key(self):
        return (self.name, self.kills, self.assists, self.deaths, self.points, self.isMe)

class Workspace:
    """Fake workspace. `fail_at` = list of call indices to return None (CreateWidgets fails)."""
    def __init__(self, fail_at=()):
        self.calls = 0
        self.fail_at = set(fail_at)
        self.creations = 0
    def create(self):
        i = self.calls; self.calls += 1
        if i in self.fail_at:
            return None
        self.creations += 1
        return f"W{i}"

class Board:
    def __init__(self, ws):
        self.ws = ws
        self.container = True          # m_RowsContainer
        self.rows = []                 # m_Rows (widgets)
        self.last = None               # m_LastSnapshot
        self.unlinks = 0
        self.render_incomplete = False
    def invalidate(self):
        self.last = None
    def init(self):
        self.invalidate()
        if not self.container:
            return False
        self.rows = []
        return True
    def clear_rows(self):
        for w in self.rows:
            if w is not None:
                self.unlinks += 1
        self.rows = []
        self.invalidate()
    def snapshot_equals(self, rows):
        if rows is None or self.last is None:
            return False
        if len(self.last) != len(rows):
            return False
        for a, b in zip(self.last, rows):
            if a is None and b is None:
                continue
            if a is None or b is None:
                return False
            if a.key() != b.key():
                return False
        return True
    def commit(self, rows):
        out = []
        for r in rows:
            if r is None:
                out.append(None)
            else:
                out.append(Data(r.name, r.kills, r.assists, r.deaths, r.points, r.isMe))
        self.last = out
    def set_data(self, rows):
        if self.snapshot_equals(rows):
            return
        self.invalidate()
        if not self.container:
            return
        self.clear_rows()
        if rows is None:
            return
        incomplete = False
        for idx, data in enumerate(rows):
            if data is None:
                continue
            row = self.ws.create()
            if row is None:
                incomplete = True
                continue
            # (text/color application is irrelevant to identity)
            self.rows.append((idx + 1, data.key()))
        self.render_incomplete = incomplete
        if not incomplete:
            self.commit(rows)

def mk(n, me_index=0):
    return [Data(f"P{i}", i, i, i, 100 - i, i == me_index) for i in range(n)]

def test_counts():
    ws = Workspace(); b = Board(ws); b.init()
    for _ in range(21):          # first render + 20 identical
        b.set_data(mk(40))
    assert ws.creations == 40, ws.creations
    assert b.unlinks == 0, b.unlinks
    assert len(b.rows) == 40

def test_failure_preserves_and_retries():
    # fail exactly one row (create call #20 in the second render pass), after successful first render of 5
    ws = Workspace(fail_at=(5 + 2,))  # first pass 0..4 ok; second pass start at 5, fail at 7
    b = Board(ws); b.init()
    b.set_data(mk(5))
    assert not b.render_incomplete and b.last is not None
    data = mk(5); data[2] = Data("P2", 999, 0, 0, 0, True)  # change to force re-render
    b.set_data(data)
    assert b.render_incomplete is True
    # subsequent rows (index 3,4) still rendered despite failure above
    assert [rank for rank, _ in b.rows] == [1, 2, 4, 5], b.rows
    assert b.last is None  # not committed
    pre_calls = ws.calls
    b.set_data(data)       # identical retry
    assert ws.calls > pre_calls, "retry must re-render"
    assert b.last is not None and not b.render_incomplete

def test_identity_all_fields_and_holes():
    b = Board(Workspace()); b.init()
    base = [Data("A",1,0,0,10,True), None, Data("B",2,1,0,9,False)]
    b.set_data(base); assert b.snapshot_equals(base)
    for mutate in (
        lambda r: setattr(r[0], "name", "A2"),
        lambda r: setattr(r[0], "kills", 2),
        lambda r: setattr(r[0], "assists", 1),
        lambda r: setattr(r[0], "deaths", 1),
        lambda r: setattr(r[0], "points", 11),
        lambda r: setattr(r[0], "isMe", False),
    ):
        rows = [Data("A",1,0,0,10,True), None, Data("B",2,1,0,9,False)]
        mutate(rows)
        assert not b.snapshot_equals(rows)
    # hole move
    assert not b.snapshot_equals([Data("A",1,0,0,10,True), Data("B",2,1,0,9,False), None])
    # hole removed (count changes)
    assert not b.snapshot_equals([Data("A",1,0,0,10,True), Data("B",2,1,0,9,False)])

def test_handle_reopen_and_null():
    ws = Workspace(); b = Board(ws); b.init()
    b.set_data(mk(4)); assert b.last is not None
    b.init()            # re-init must invalidate
    assert b.last is None
    b.set_data(None)    # null input
    assert b.last is None
    b.set_data(mk(4));  # rebuild
    pre = ws.creations
    b.set_data(mk(4))
    assert ws.creations == pre, "identical after reopen must skip"


class ScoreboardSnapshotReferenceTests(unittest.TestCase):
    def test_idle_40_rows(self):
        test_counts()

    def test_failed_widget_keeps_following_ranks_and_retries(self):
        test_failure_preserves_and_retries()

    def test_order_holes_and_all_visible_fields(self):
        test_identity_all_fields_and_holes()

    def test_reopen_and_null_payload(self):
        test_handle_reopen_and_null()
