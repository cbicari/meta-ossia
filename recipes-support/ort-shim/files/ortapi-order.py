import re,sys
def entries(path):
    s=open(path).read()
    s=re.sub(r"/\*.*?\*/", "", s, flags=re.S); s=re.sub(r"//[^\n]*", "", s)
    i=s.index("struct OrtApi {"); depth=0; j=i
    while True:
        c=s[j]
        if c=="{": depth+=1
        elif c=="}":
            depth-=1
            if depth==0: break
        j+=1
    body=s[i+len("struct OrtApi {"):j]
    pat=re.compile(r"ORT_API2_STATUS\(\s*(\w+)|ORT_CLASS_RELEASE2?\(\s*(\w+)\s*\)|\(\s*ORT_API_CALL\s*\*\s*(\w+)\s*\)|ORT_API_T\(\s*[^,]+,\s*(\w+)")
    out=[]
    for m in pat.finditer(body):
        if m.group(2): out.append("Release"+m.group(2))
        else: out.append(next(g for g in m.groups() if g))
    return out
a=entries(sys.argv[1]); b=entries(sys.argv[2])
print("1.16:", len(a), "entries; 1.33:", len(b))
print("prefix identical:", a==b[:len(a)])
open("ortapi-1.33.txt","w").write("\n".join(f"{k} {n}" for k,n in enumerate(b)))
for k in range(len(a), min(len(a)+25, len(b))): print(k, b[k])
