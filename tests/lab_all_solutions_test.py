"""Developer validation of every solved notebook (NumPy/Matplotlib are test tools only).

The shipped reader is HTML/CSS/JavaScript and has no Python dependencies.
Run: MPLBACKEND=Agg python3 tests/lab_all_solutions_test.py
"""
import contextlib,io,json,os,random,unittest,itertools
from pathlib import Path
from unittest.mock import patch
os.environ['MPLBACKEND']='Agg'
import numpy as np
import matplotlib.pyplot as plt
ROOT=Path(__file__).resolve().parents[1]
NOTEBOOKS=ROOT/'shared/lab/notebooks'
MANIFEST=json.loads((ROOT/'shared/lab/problems.json').read_text())
def load(id,driver=False):
    n=json.loads((NOTEBOOKS/(id+'.solved.ipynb')).read_text());ns={}
    with contextlib.redirect_stdout(io.StringIO()),patch.object(plt,'show'):
        for index,cell in enumerate(n['cells']):
            if cell['cell_type']=='code' and (driver or index<5 or (id=='Category06_Problem01' and index<7)):
                exec(compile(''.join(cell['source']),f'{id}:cell{index+1}','exec'),ns)
    plt.close('all');return ns
class AllSolutionsTest(unittest.TestCase):
    def test_all_complete_notebooks_execute(self):
        for item in MANIFEST:
            with self.subTest(problem=item['id']):
                ns=load(item['id'],True)
                for name in ('episode_rewards','rewards_history','episode_steps','steps_history'):
                    if name in ns:self.assertTrue(np.all(np.isfinite(ns[name])))
                if 'agent' in ns and hasattr(ns['agent'],'q_table'):
                    self.assertTrue(np.all(np.isfinite(ns['agent'].q_table)))
    def test_every_q_learning_policy_and_update(self):
        ids=[p['id'] for p in MANIFEST if p['tags'][0]=='Q-learning']
        for id in ids:
            with self.subTest(problem=id):
                ns=load(id)
                cls=ns.get('QLearningAgent') or ns.get('FlappyQLearningAgent') or ns['PursuitEvasionAgent']
                agent=cls() if id.startswith('Category05') else cls(16,4)
                state=(1,2) if id.startswith('Category05') else 0
                nxt=(2,3) if id.startswith('Category05') else 1
                def index(s,a):return s+(a,) if isinstance(s,tuple) else (s,a)
                count=agent.q_table.shape[-1]
                agent.epsilon=0;agent.q_table[state]=np.arange(count)
                self.assertEqual({agent.choose_action(state) for _ in range(20)},{count-1})
                agent.epsilon=1
                self.assertEqual({agent.choose_action(state) for _ in range(200)},set(range(count)))
                if id.startswith('Category11'):
                    agent.epsilon=0;agent.q_table[state]=[5,1,5,0]
                    self.assertEqual({agent.choose_action(state) for _ in range(100)},{0,2})
                agent.q_table[index(state,0)]=2;agent.q_table[nxt]=1000
                agent.update_agent(state,0,10,nxt,True)
                self.assertAlmostEqual(agent.q_table[index(state,0)],2+agent.alpha*8)
                agent.q_table[index(state,0)]=2;agent.q_table[nxt]=5
                agent.update_agent(state,0,1,nxt,False)
                self.assertAlmostEqual(agent.q_table[index(state,0)],2+agent.alpha*(1+agent.gamma*5-2))
    def test_cleaning_reflex_and_action_values(self):
        for suffix in ('01','02'):
            ns=load('Category03_Problem'+suffix);agent=ns['SmartCleaningAgent'](alpha=.2)
            percept={'battery':80,'dirt':True,'valid_moves':['LEFT','RIGHT']}
            self.assertEqual(agent.choose_action(percept),'CLEAN')
            percept['dirt']=False
            self.assertEqual({agent.choose_action(percept) for _ in range(100)},{'LEFT','RIGHT'})
            agent.update_agent(percept,'RIGHT',10,percept,False)
            self.assertAlmostEqual(agent.q['RIGHT'],2)
            agent.update_agent(percept,'RIGHT',-3,percept,False)
            self.assertAlmostEqual(agent.q['RIGHT'],1)
            if suffix=='02':
                percept.update(battery=20,dirt=True)
                self.assertEqual(agent.choose_action(percept),'RECHARGE')
                agent.update_agent(percept,'RECHARGE',-2,percept,False)
                self.assertEqual(agent.min_battery,20)
                self.assertEqual(agent.battery_history[-2:],[20,20])
    def test_traffic_ties_and_nonnegative_reduction(self):
        for suffix,attr in [('01','service_estimate'),('02','wait_estimate')]:
            ns=load('Category09_Problem'+suffix);agent=ns['TrafficLightAgent'](alpha=.5)
            self.assertEqual(agent.choose_action((8,2)),0)
            self.assertEqual(agent.choose_action((1,3)),1)
            self.assertEqual(agent.choose_action((4,4)),1)
            agent.update_agent((8,2),1,-4,(2,2),False)
            self.assertEqual(getattr(agent,attr).tolist(),[0,3])
            agent.update_agent((2,2),1,-8,(4,4),False)
            self.assertEqual(getattr(agent,attr).tolist(),[0,1.5])
    def test_cooperative_mask_and_terminal_bootstrap(self):
        ns=load('Category07_Problem01');choose=ns['choose_action'];update=ns['update_q_value']
        q=np.array([100.,2.,100.,2.])
        self.assertEqual({choose((0,1,0,1),q,0) for _ in range(100)},{1,3})
        self.assertEqual({choose((0,1,0,0),q,1) for _ in range(100)},{1})
        self.assertEqual(choose((0,0,0,0),q,1),-1)
        update(q,1,10,(0,0,0,0),alpha=.5,gamma=.9);self.assertEqual(q[1],6)
        update(q,3,1,(0,1,0,0),alpha=.5,gamma=.9);self.assertAlmostEqual(q[3],4.2)
    def test_dominance_exhaustive_reference(self):
        ns=load('Category06_Problem01');find=ns['find_dominated'];orders=ns['all_elimination_orders'];is_nash=ns['is_nash']
        # Independent brute-force recursion on many small games, including weak-order dependence.
        def ref(A,B,rows,cols,weak):
            def dominated(P,own,other):
                return [i for i in own if any(k!=i and all(P[k,j]>=P[i,j] for j in other) and (any(P[k,j]>P[i,j] for j in other) if weak else all(P[k,j]>P[i,j] for j in other)) for k in own)]
            dr=dominated(A,rows,cols);dc=dominated(B.T,cols,rows)
            if not dr and not dc:return {(rows,cols)}
            result=set()
            for i in dr:result |= ref(A,B,tuple(r for r in rows if r!=i),cols,weak)
            for j in dc:result |= ref(A,B,rows,tuple(c for c in cols if c!=j),weak)
            return result
        rng=np.random.default_rng(19)
        for _ in range(60):
            A=rng.integers(0,4,size=(3,3));B=rng.integers(0,4,size=(3,3))
            for weak in (False,True):self.assertEqual(orders(A,B,weak),ref(A,B,(0,1,2),(0,1,2),weak))
            for i,j in itertools.product(range(3),repeat=2):
                self.assertEqual(is_nash(A,B,i,j),all(A[i,j]>=A[k,j] for k in range(3)) and all(B[i,j]>=B[i,k] for k in range(3)))
        self.assertEqual(find(np.ones((2,2)),[0,1],[0,1],weak=True),[])
        self.assertEqual(ns['iterated_elimination'](ns['A'],ns['B'])[:2],([0],[0]))
    def test_contract_constraints_utilities_feedback(self):
        for suffix in ('01','02'):
            ns=load('Category10_Problem'+suffix);manager=ns['BiddingManager'](len(ns['CONTRACTORS']),epsilon=0)
            env=ns['EnvironmentEngine']();state=env.reset();req=state['request']
            # Independently calculate each scenario's maximizer.
            for _ in ns['REQUESTS']:
                req=state['request'];feasible=[b for b in state['bids'] if b['capacity']>=req['qty'] and b['price']<=req['budget'] and b['eta']<=req['deadline'] and b['metric']>=req['min_metric'] and (not req['need_flag'] or b['capability'])]
                def score(b):
                    if suffix=='01':return req['priority']*(9*(req['deadline']-b['eta'])+5*b['quality'])+14*manager.gamma*manager.trust[b['id']]-.32*b['price']-4*(1-b['metric'])
                    return req['priority']*(9*b['quality']+5*manager.trust[b['id']])-.3*b['price']-2.2*b['eta']+3*b['metric']
                expected=sorted(feasible,key=lambda b:(-score(b),b['id']))[0]['id'] if feasible else -1
                action=manager.choose_action(state);self.assertEqual(action,expected)
                nxt,reward,done,feedback=env.step(action)
                before=manager.trust.copy();work=manager.workload.copy()
                ns['update_agent'](manager,state,action,feedback)
                if feedback['awarded']:
                    signal=.7*feedback['success']+.3*feedback['on_time'] if suffix=='01' else .6*feedback['success']+.4*feedback['observed_quality']
                    for i in feedback['selected']:
                        self.assertAlmostEqual(manager.trust[i],(1-manager.alpha)*before[i]+manager.alpha*signal)
                        self.assertEqual(manager.workload[i],work[i]+1)
                state=nxt
            req=dict(ns['REQUESTS'][0],need_flag=1)
            good=dict(id=0,capacity=req['qty'],price=req['budget'],eta=req['deadline'],metric=req['min_metric'],quality=.9,capability=1)
            self.assertEqual(manager.choose_action(dict(request=req,bids=[good])),0)
            for key,value in [('capacity',req['qty']-1),('price',req['budget']+.1),('eta',req['deadline']+.1),('metric',req['min_metric']-.01),('capability',0)]:
                self.assertEqual(manager.choose_action(dict(request=req,bids=[dict(good,**{key:value})])),-1,key)
            # Stable ties must not depend on bid order; exploration must reach both feasible bidders.
            manager.trust[:]=.5
            tied=dict(request=req,bids=[dict(good,id=1),good])
            self.assertEqual(manager.choose_action(tied),0)
            manager.epsilon=1
            self.assertEqual({manager.choose_action(tied) for _ in range(200)},{0,1})
            before=manager.trust.copy();work=manager.workload.copy()
            ns['update_agent'](manager,None,-1,dict(awarded=False))
            np.testing.assert_array_equal(before,manager.trust);np.testing.assert_array_equal(work,manager.workload)
if __name__=='__main__':unittest.main(verbosity=2)
