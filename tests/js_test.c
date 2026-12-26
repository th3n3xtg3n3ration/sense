// Copyright 2026 The Sense Authors
// SPDX-License-Identifier: MIT

// Runs programs in the small JavaScript, and then thousands of broken ones.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../user/js.h"

static char out[4096];
static struct val say(struct js *j, struct val self, struct val *a, int n)
{
	(void)self;
	for (int i = 0; i < n; i++)
		if (strlen(out) < 3000)
			strncat(out, js_to_str(j, a[i]), 900), strcat(out, i + 1 < n ? " " : "|");
	return (struct val){.t = V_UNDEF};
}

static const char *run(const char *src)
{
	struct js *j = js_new(8 << 20, 3000000);
	js_give(j, "say", say);
	out[0] = 0;
	if (!js_run(j, src))
		strcat(out, "! "), strcat(out, js_error(j));
	js_gc(j);
	if (js_has(j, "later") && !js_call(j, "later", NULL, 0))
		strcat(out, "! "), strcat(out, js_error(j));
	js_free(j);
	return out;
}

static const char *const T[][2] = {
	{"say(1+2*3, 7/2, 2**10, 0.1+0.2, 1e21, 1/3, -5%3, 10%0)", "7 3.5 1024 0.3 1e+21 0.333333333333333 -2 NaN|"},
	{"say('a'+1+2, 1+2+'a', '5'*2, `x${1+1}y${`in ${3}`}`)", "a12 3a 10 x2yin 3|"},
	{"let a=[3,1,2]; a.sort(); say(a, a.length, a.map(x=>x*2).join('-')); a.sort((x,y)=>y-x); say(a)", "1,2,3 3 2-4-6|3,2,1|"},
	{"const o={x:1,'y z':2,[1+2]:3,f(){return this.x}}; say(o.f(), o['y z'], o[3], Object.keys(o))", "1 2 3 x,y z,3,f|"},
	{"function f(n){return n<2?n:f(n-1)+f(n-2)} say(f(15))", "610|"},
	{"let s=0; for(let i=0;i<10;i++){ if(i==3)continue; if(i==7)break; s+=i } say(s)", "18|"},
	{"let fs=[]; for(let i=0;i<3;i++) fs.push(()=>i); say(fs.map(f=>f()))", "0,1,2|"},
	{"outer: for(let i=0;i<3;i++){ for(let k=0;k<3;k++){ if(k==1) continue outer; if(i==2) break outer; say(i,k) } }", "0 0|1 0|"},
	{"class A{constructor(n){this.n=n} hi(){return 'A'+this.n}} class B extends A{ z=5; constructor(){super(7);this.m=1} hi(){return super.hi()+'B'+this.z}} "
	 "let b=new B(); say(b.hi(), b instanceof A, b.m)", "A7B5 true 1|"},
	{"let {x,y:{z=4},...r}={x:1,y:{},p:2,q:3}; let [a,,b=9,...c]=[1,2,undefined,4,5]; say(x,z,Object.keys(r),a,b,c)", "1 4 p,q 1 9 4,5|"},
	{"let a=1,b=2; [a,b]=[b,a]; say(a,b); let q; say(q?.x, q ?? 'none')", "2 1|undefined none|"},
	{"try{ null.x }catch(e){ say(e.message) } finally{ say('f') }", "cannot read x of null|f|"},
	{"switch(3){case 1: say(1); case 3: say(3); case 4: say(4); break; default: say('d')}", "3|4|"},
	{"say('Merhaba dünya'.length, 'ığüşöç'.toUpperCase(), 'dünya'[1], 'a,b'.split(','), 'şey'.split(''), 'abcabc'.replace('b','X').indexOf('bc'))",
	 "13 IĞÜŞÖÇ ü a,b ş,e,y 4|"},
	{"say((3.14159).toFixed(2), (5).toFixed(1), (255).toString(16), parseInt('42px'), Number('3.5'), isNaN(Number('x')), String(5).padStart(3,'0'))",
	 "3.14 5.0 ff 42 3.5 true 005|"},
	{"say(Math.max(1,5,3), Math.floor(-1.5), Math.round(2.5), Math.hypot(3,4), Math.sin(Math.PI/2), Math.atan2(1,1).toFixed(4), Math.exp(1).toFixed(5), Math.log(10).toFixed(5))",
	 "5 -2 3 5 1 0.7854 2.71828 2.30259|"},
	{"say([1,2,3,4].reduce((a,b)=>a+b), [1,2,3].includes(2), Array.from({length:3},(_, i)=>i*i), [[1],[2,3]].flat(), Array(3).fill(0), [1,2,3,4,5].splice(1,2))",
	 "10 true 0,1,4 1,2,3 0,0,0 2,3|"},
	{"let g=new Array(2).fill(null).map(()=>new Array(2).fill(1)); g[0][1]=5; say(JSON.stringify(g), JSON.stringify({a:'x\"',b:[true,null]}))",
	 "[[1,5],[1,1]] {\"a\":\"x\\\"\",\"b\":[true,null]}|"},
	{"let n=0\nn++\n++n\nconst f=function(a,b=2){return a*b}\nsay(n, f(4), typeof f, typeof zz)\nvar h = 1; { var h = 2 } say(h)", "2 8 function undefined|2|"},
	{"let k=0; function later(){ k++; say(k) } later()", "1|2|"},
	{"for(const [k,v] of Object.entries({a:1,b:2})) say(k,v); for(const i in {p:1}) say(i); for(const c of 'aç') say(c)", "a 1|b 2|p|a|ç|"},
	{"function a(){ return b() } function b(){ if(true){ return 5 } } say(a()); { function inner(){return 1} say(inner()) }", "5|1|"},
	{"let t={n:1}; t.n+=5; t['n']*=2; t.m\?\?=3; say(t.n--, t.n, t.m, delete t.m, 'm' in t)", "12 11 3 true false|"},
	{"say([5,1,10].sort(), ['b','a'].sort((a,b)=>a<b?-1:1), [1,2]+'', {}+'' )", "1,10,5 a,b 1,2 [object Object]|"},
	{"say(1<2&&2<3, !0, 5&3, 5|3, 5^3, ~5, 1<<4, -8>>1, -1>>>28, void 0, null==undefined, '1'==1, '1'===1)", "true true 1 7 6 -6 16 -4 15 undefined true true false|"},
	{"let x = 5;\nlet y = x +* 2;", "! expected a value before * (line 2)"},
	{"let a=1;\n\nfoo(3)", "! foo is not defined (line 3)"},
	{"while(true){}", "! it ran for too long, perhaps a loop has no end (line 1)"},
	{"function f(){f()} f()", "! a function calls itself too many times (line 1)"},
	{"let s='x'; while(1) s+=s", "! "},
	{"let a=[]; try { while(1) a.push(a) } catch(e) { say('no') }", "! "},
	{"const c=1; c=2", "! a const cannot change: c (line 1)"},
	{"throw new Error('boom')", "! boom (line 1)"},
	{"let o={a:{b:1}}; o.a.c.d = 3", "! cannot store in undefined (line 1)"},
	{"/a/.test('a')", "! regular expressions are not supported (line 1)"},
	{"say(Math.nope(1))", "! nope is not a function (line 1)"},
	{"let o=JSON.parse(' {\"a\":[1,-2.5,true,null,{\"b\":\"x\\\\ny\"}],\"c\":{}} '); say(o.a[1], o.a.length, o.a[4].b.length, JSON.stringify(o.c))", "-2.5 5 3 {}|"},
	{"JSON.parse('[1,')", "! JSON.parse: this is not JSON (line 1)"},
	{"let r=Math.random(); say(r>=0&&r<1, r!=Math.random())", "true true|"},
	{"let o={}; o.o=o; say(JSON.stringify(o))", "! too deep (line 1)"},
};

int main(int argc, char **argv)
{
	int bad = 0, n = sizeof T / sizeof *T;
	for (int i = 0; i < n; i++) {
		const char *r = run(T[i][0]);
		int whole = strcmp(T[i][1], "! ");
		if (whole ? strcmp(r, T[i][1]) : strncmp(r, "! ", 2))
			bad++, printf("js: %s\n  gives  %s\n  not    %s\n", T[i][0], r, T[i][1]);
	}
	// Pieces of good programs, put together wrongly. None of them may crash.
	unsigned seed = argc > 1 ? (unsigned)atoi(argv[1]) : 1, rounds = argc > 2 ? (unsigned)atoi(argv[2]) : 4000;
	static const char *const W[] = {"(", ")", "{", "}", "[", "]", ";", ",", ".", "=>", "=", "...", "`", "${", "'", "let ", "const ", "for(", "of ", "in ", "class A", "super(",
		"new ", "return ", "break ", "x", "y", "a.", "1", "0", "-1", "1e9", "null", "?.", "??", "++", "**", "/", "//", "/*", "\\u{", "ş", "function f", "this", "try{", "catch(e){",
		".length=", ".splice(", ".sort(", ".slice(", ".repeat(", ".padStart(", "Array(", "delete ", "switch(", "case ", "extends A{"};
	srand(seed);
	for (unsigned r = 0; r < rounds; r++) {
		char s[2048];
		size_t k = 0;
		const char *base = T[(unsigned)rand() % (unsigned)n][0], *second = T[(unsigned)rand() % (unsigned)n][0];
		if (strstr(base, "while") || strstr(second, "while"))
			continue;
		k = (size_t)snprintf(s, sizeof s, "%.*s%s", rand() % 200, base, second + (size_t)rand() % strlen(second));
		for (int e = rand() % 6; e--;) {
			const char *w = W[(size_t)rand() % (sizeof W / sizeof *W)];
			size_t at = (size_t)rand() % (k + 1), l = strlen(w), cut = (size_t)rand() % 8;
			if (cut > k - at)
				cut = k - at;
			if (k + l >= sizeof s)
				break;
			memmove(s + at + l, s + at + cut, k - at - cut + 1), memcpy(s + at, w, l);
			k += l - cut;
		}
		if (argc > 3)
			fprintf(stderr, "%s\n--\n", s);
		run(s);
	}
	printf("js: %s, %d programs, %u broken ones\n", bad ? "FAILED" : "ok", n, rounds);
	return bad != 0;
}
