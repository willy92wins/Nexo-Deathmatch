
"""Source-level cost model for 45c167a RoundManager HUD_SELF. No engine timing."""
import unittest

def collect(rows, online):
    rows = [r for r in rows if r[1] and r[0] in online]
    def key(r):
        return (-r[2],r[3], r[4]==0,r[4])
    for i in range(len(rows)):
        j = min(range(i,len(rows)),key=lambda j:key(rows[j]))
        rows[i], rows[j] = rows[j], rows[i]
    return rows

def payloads(rows, online, share):
    recipients=[r for r in rows if r[1] and r[0] in online]
    if share and recipients:
        ranks={r[0]:i+1 for i,r in enumerate(collect(rows,online))}
        return [(r[0],r[2],ranks[r[0]]) for r in recipients],1
    return [(r[0],r[2],next(i+1 for i,a in enumerate(collect(rows,online)) if a[0]==r[0])) for r in recipients], len(recipients)

class Fanout(unittest.TestCase):
    def test_exact_parity_and_expected_tiebreaks(self):
        rows=[("a",True,4,0,9),("off",True,99,0,1),("b",True,4,0,7),
              ("c",True,4,1,1),("spec",False,99,0,1),("d",True,4,0,0)]
        online={"a","b","c","spec","d"}
        self.assertEqual(payloads(rows,online,False)[0],payloads(rows,online,True)[0])
        self.assertEqual(payloads(rows,online,True)[0],[("a",4,2),("b",4,1),("c",4,4),("d",4,3)])
        online.remove("b")
        self.assertEqual(payloads(rows,online,False)[0],payloads(rows,online,True)[0])
        self.assertEqual(payloads(rows,online,True)[0][0],("a",4,1))

    def test_sort_count_per_broadcast(self):
        rows=[(str(i),True,i%10,i%3,i) for i in range(40)]
        ids={r[0] for r in rows}
        a, old=payloads(rows,ids,False)
        b, new=payloads(rows,ids,True)
        self.assertEqual(a,b)
        self.assertEqual((old,new),(40,1))
        self.assertEqual((old*780,new*780),(31200,780))

if __name__=="__main__":
    unittest.main(verbosity=2)
