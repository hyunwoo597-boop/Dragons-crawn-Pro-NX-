import struct
R='zero at v0 v1 a0 a1 a2 a3 t0 t1 t2 t3 t4 t5 t6 t7 s0 s1 s2 s3 s4 s5 s6 s7 t8 t9 k0 k1 gp sp s8 ra'.split()
S={0:'sll',2:'srl',3:'sra',4:'sllv',6:'srlv',7:'srav',8:'jr',9:'jalr',12:'syscall',13:'break',15:'sync',16:'mfhi',17:'mthi',18:'mflo',19:'mtlo',20:'dsllv',22:'dsrlv',23:'dsrav',24:'mult',25:'multu',26:'div',27:'divu',28:'dmult',29:'dmultu',30:'ddiv',31:'ddivu',32:'add',33:'addu',34:'sub',35:'subu',36:'and',37:'or',38:'xor',39:'nor',42:'slt',43:'sltu',44:'dadd',45:'daddu',46:'dsub',47:'dsubu',52:'teq',56:'dsll',58:'dsrl',59:'dsra',60:'dsll32',62:'dsrl32',63:'dsra32'}
I={8:'addi',9:'addiu',10:'slti',11:'sltiu',12:'andi',13:'ori',14:'xori',15:'lui',24:'daddi',25:'daddiu'}
M={26:'ldl',27:'ldr',32:'lb',33:'lh',34:'lwl',35:'lw',36:'lbu',37:'lhu',38:'lwr',39:'lwu',40:'sb',41:'sh',42:'swl',43:'sw',44:'sdl',45:'sdr',46:'swr',47:'cache',48:'ll',49:'lwc1',53:'ldc1',55:'ld',56:'sc',57:'swc1',61:'sdc1',63:'sd'}
B={4:'beq',5:'bne',6:'blez',7:'bgtz',20:'beql',21:'bnel',22:'blezl',23:'bgtzl'}
RI={0:'bltz',1:'bgez',2:'bltzl',3:'bgezl',16:'bltzal',17:'bgezal'}
F={0:'add',1:'sub',2:'mul',3:'div',4:'sqrt',5:'abs',6:'mov',7:'neg',8:'round.l',9:'trunc.l',10:'ceil.l',11:'floor.l',12:'round.w',13:'trunc.w',14:'ceil.w',15:'floor.w',32:'cvt.s',33:'cvt.d',36:'cvt.w',37:'cvt.l'}
CF=['f','un','eq','ueq','olt','ult','ole','ule','sf','ngle','seq','ngl','lt','nge','le','ngt']
FM={16:'s',17:'d',20:'w',21:'l'}
def s16(w): w&=0xffff; return w-0x10000 if w&0x8000 else w
def valid(w):
    op=w>>26
    if op==0:
        fn=w&63
        if fn not in S: return False
        if fn in(0,2,3,56,58,59,60,62,63) and (w>>21&31): return False
        if fn in(0x20,0x21,0x22,0x23,0x24,0x25,0x26,0x27,0x2a,0x2b,0x2c,0x2d,0x2e,0x2f,4,6,7) and (w>>6&31): return False
        if fn==8 and (w&0x1fffc0): return False
        if fn==9 and (w&0x1f07c0): return False
        return True
    if op==1: return (w>>16&31) in RI
    if op in(2,3) or op in I or op in M or op in B: return not(op==15 and (w>>21&31))
    if op==16:
        rs=w>>21&31; return (rs in(0,4) and not w&0x7ff) or (rs==16 and (w&63) in(1,2,6,8,24))
    if op==17:
        rs=w>>21&31
        if rs in(0,1,2,4,5,6): return not w&0x7ff
        if rs==8: return (w>>16&31)<4
        if rs in(16,17): return (w&63) in F or (w&63)>=48
        if rs in(20,21): return (w&63) in(32,33)
    return False
def dis(w,pc):
    op=w>>26; rs=w>>21&31; rt=w>>16&31; rd=w>>11&31; sa=w>>6&31; im=s16(w)
    if w==0: return 'nop'
    if op==0:
        fn=w&63; n=S.get(fn)
        if not n: return '.word %08x'%w
        if fn in(0,2,3,56,58,59,60,62,63): return '%s %s, %s, %d'%(n,R[rd],R[rt],sa)
        if fn in(4,6,7,20,22,23): return '%s %s, %s, %s'%(n,R[rd],R[rt],R[rs])
        if fn==8: return 'jr '+R[rs]
        if fn==9: return 'jalr '+R[rs]
        if fn in(16,18): return n+' '+R[rd]
        if fn in(17,19): return n+' '+R[rs]
        if 24<=fn<32: return '%s %s, %s'%(n,R[rs],R[rt])
        if fn in(12,13,15): return n+' %d'%(w>>6&0xfffff)
        if fn in(33,37,45) and rt==0: return 'move %s, %s'%(R[rd],R[rs])
        return '%s %s, %s, %s'%(n,R[rd],R[rs],R[rt])
    if op==1: return '%s %s, %08x'%(RI.get(rt,'?'),R[rs],pc+4+im*4)
    if op in(2,3): return '%s %08x'%('j' if op==2 else 'jal',(pc&0xf0000000)|(w&0x3ffffff)<<2)
    if op in B: return '%s %s, %s, %08x'%(B[op],R[rs],R[rt],pc+4+im*4) if op in(4,5,20,21) else '%s %s, %08x'%(B[op],R[rs],pc+4+im*4)
    if op==15: return 'lui %s, 0x%x'%(R[rt],w&0xffff)
    if op in(12,13,14): return '%s %s, %s, 0x%x'%(I[op],R[rt],R[rs],w&0xffff)
    if op in I: return 'li %s, %d'%(R[rt],im) if rs==0 and op==9 else '%s %s, %s, %d'%(I[op],R[rt],R[rs],im)
    if op in M:
        t='$f%d'%rt if op in(49,53,57,61) else ('%d'%rt if op==47 else R[rt]); return '%s %s, %d(%s)'%(M[op],t,im,R[rs])
    if op==16:
        if rs==0: return 'mfc0 %s, c%d'%(R[rt],rd)
        if rs==4: return 'mtc0 %s, c%d'%(R[rt],rd)
        return {1:'tlbr',2:'tlbwi',6:'tlbwr',8:'tlbp',24:'eret'}.get(w&63,'cop0?')
    if op==17:
        if rs in(0,1,2,4,5,6): return '%s %s, $f%d'%({0:'mfc1',1:'dmfc1',2:'cfc1',4:'mtc1',5:'dmtc1',6:'ctc1'}[rs],R[rt],rd)
        if rs==8: return 'bc1%s %08x'%(['f','t','fl','tl'][rt&3],pc+4+im*4)
        fn=w&63
        if fn>=48: return 'c.%s.%s $f%d, $f%d'%(CF[fn-48],FM.get(rs,'?'),rd,rt)
        n=F.get(fn,'?'); 
        return '%s.%s $f%d, $f%d'%(n,FM.get(rs,'?'),sa,rd)+(', $f%d'%rt if fn<4 else '')
    return '.word %08x'%w
def words(d,o,n): return struct.unpack('>%dI'%n,d[o:o+4*n])
if __name__=='__main__':
    import sys
    d=open(sys.argv[1],'rb').read(); o=int(sys.argv[2],16); v=int(sys.argv[3],16); n=int(sys.argv[4],16)//4
    for i,w in enumerate(words(d,o,n)): print('%07x %08x %08x  %s'%(o+i*4,v+i*4,w,dis(w,v+i*4)))
