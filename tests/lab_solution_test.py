"""Algorithm and notebook provenance checks; standard library only."""
import ast,json,random,math,unittest
from pathlib import Path
from types import SimpleNamespace
ROOT=Path(__file__).resolve().parents[1]
LAB=ROOT/'shared/lab/notebooks'
original=json.loads((LAB/'Category01_Problem01.original.ipynb').read_text())
solved=json.loads((LAB/'Category01_Problem01.solved.ipynb').read_text())
class Table:
    def __init__(self,shape):self.rows=[[0.0]*shape[1] for _ in range(shape[0])]
    def __getitem__(self,index):return self.rows[index[0]][index[1]] if isinstance(index,tuple) else self.rows[index]
    def __setitem__(self,index,value):self.rows[index[0]][index[1]]=value
# The scaffold needs just these table operations. No NumPy/Matplotlib dependency in this test or reader.
np=SimpleNamespace(zeros=Table,argmax=lambda row:max(range(len(row)),key=row.__getitem__),max=max,mean=lambda values:sum(values)/len(values),random=random.Random())
namespace=dict(np=np,random=random)
for index in (1,2,3,4):
 tree=ast.parse(''.join(solved['cells'][index]['source']))
 tree.body=[node for node in tree.body if not isinstance(node,(ast.Import,ast.ImportFrom))]
 exec(compile(tree,'notebook','exec'),namespace)
Agent=namespace['QLearningAgent']
class SolutionTest(unittest.TestCase):
    def test_preserved_scaffold(self):
        self.assertEqual(len(solved['cells']),7)
        for i,(a,b) in enumerate(zip(original['cells'],solved['cells'])):
            if i not in (3,4):self.assertEqual(a,b)
            else:
                start='### >>> YOUR CODE HERE <<< ###';end='### ========================== ###'
                before=''.join(a['source']);after=''.join(b['source'])
                self.assertEqual(before.split(start)[0],after.split(start)[0])
                self.assertEqual(before.split(end)[1],after.split(end)[1])
                self.assertEqual(before.split(start)[1].split(end)[0].strip(),'pass')
    def test_all_notebooks_preserve_locked_cells(self):
        manifest=json.loads((LAB.parent/'problems.json').read_text())
        self.assertEqual(len(manifest),20)
        for problem in manifest:
            with self.subTest(problem=problem['id']):
                before=json.loads((LAB/(problem['id']+'.original.ipynb')).read_text())
                after=json.loads((LAB/(problem['id']+'.solved.ipynb')).read_text())
                self.assertEqual(len(before['cells']),len(after['cells']))
                self.assertEqual(before['metadata'],after['metadata'])
                editable={3,4,5,6} if problem['id']=='Category06_Problem01' else {3,4}
                for index,(a,b) in enumerate(zip(before['cells'],after['cells'])):
                    self.assertEqual({k:v for k,v in a.items() if k!='source'},{k:v for k,v in b.items() if k!='source'})
                    if index not in editable:self.assertEqual(a,b)
                    if b['cell_type']=='code':
                        tree=ast.parse(''.join(b['source']))
                        if index in editable:
                            self.assertFalse(any(isinstance(node,ast.Pass) for node in ast.walk(tree)))
    def test_greedy_and_exploratory_actions(self):
        agent=Agent(16,4,epsilon=0);agent.q_table[0,2]=10
        self.assertEqual({agent.choose_action(0) for _ in range(40)},{2})
        agent.epsilon=1;random.seed(42)
        self.assertEqual({agent.choose_action(0) for _ in range(200)},{0,1,2,3})
    def test_terminal_transition_does_not_bootstrap(self):
        agent=Agent(16,4);agent.q_table[0,0]=2;agent.q_table[15,1]=1000
        agent.update_agent(0,0,10,15,True)
        self.assertAlmostEqual(agent.q_table[0,0],2.8)
    def test_nonterminal_bellman_target(self):
        agent=Agent(16,4);agent.q_table[0,0]=2;agent.q_table[1,2]=5
        agent.update_agent(0,0,1,1,False)
        self.assertAlmostEqual(agent.q_table[0,0],2.35)
    def test_seeded_training_and_optimal_safe_route(self):
        random.seed(42)
        exec(''.join(solved['cells'][5]['source']),namespace)
        env=namespace['GridWorldEnv']();agent=namespace['agent'];agent.epsilon=0
        state=env.reset();route=[tuple(env.agent_pos)];reward=0
        for _ in range(50):
            state,r,done=env.step(agent.choose_action(state));route.append(tuple(env.agent_pos));reward+=r
            if done:break
        self.assertEqual(route[-1],(3,3));self.assertEqual(len(route)-1,6)
        self.assertNotIn((1,1),route);self.assertNotIn((2,2),route);self.assertEqual(reward,5)
        print('Verified greedy route:',route)
if __name__=='__main__':unittest.main(verbosity=2)
