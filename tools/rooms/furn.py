"""furn.py : every piece of furniture: the game's name -> what makes it"""
import living as Lv
FURN={'sofa':Lv.sofa,'telly':Lv.telly,'fire07':Lv.fire,'biglamp':Lv.lamp,'plant1':Lv.plant,'radiotab':Lv.radio,'coftable':Lv.table,'rug02':Lv.rug}
living_shell=lambda:Lv.shell2()

def exact(f):
    """the original faces a piece keeps lie at their true depth"""
    def g(): m=f(); m.keep=[(a|256,b) for a,b in m.keep]; return m
    return g
FURN={k:exact(f) for k,f in FURN.items()}
import furn_a
FURN.update(furn_a.F)
import furn_b
FURN.update(furn_b.F)
import furn_c
FURN.update(furn_c.F)
