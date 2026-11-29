import numpy as np
from scipy.optimize import least_squares
from math import cos,sin,pi
V=lambda a:np.array((cos(a),sin(a)))
L=lambda a:np.array((-sin(a),cos(a)))
# Length between Amphenol's cable assembly datums. Keep both end sections straight.
def sections(v, length, lead=30, rear=34):
 a,b,mid,lead,rear=v;r=18.;end=1.5*pi
 return [(lead,V(a)),(r*(b-a),L(a)-L(b)),(mid,V(b)),(r*(b-end),L(end)-L(b)),(rear,V(end))]
def solve(length):
 def error(v):
  rows=sections(v,length)
  p=np.array([83.,-28.])
  for i,(n,d) in enumerate(rows):p+=d*(18. if i in (1,3) else n)
  return [*(p-np.array([100.,-125.])),sum(t[0] for t in rows)-length]
 # First and second turns positive then negative, so middle points SE.
 v=least_squares(error,[3.7,5.7,45,26,39],bounds=([1.7,4.72,0,25.4,32],[4.7,7.0,105,55,80]),max_nfev=4000,gtol=1e-12,ftol=1e-12,xtol=1e-12);assert max(abs(v.fun))<1e-5,v
 return v.x
if __name__=='__main__':
 for l in [146.05,152.4,158.75]:
  v=solve(l);print(l,v,[(round(n,2),d.round(2)) for n,d in sections(v,l)])
