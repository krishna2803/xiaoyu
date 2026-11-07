; callees for the abi test, every function has more arguments than there
; are registers. one backend compiles this, the other main.ll

define i64 @sum_ints(i32 %a, i32 %b, i32 %c, i32 %d, i32 %e, i32 %f,
                     i32 %g, i32 %h, i32 %i, i32 %j, i64 %k, i32 %l) {
entry:
  %ab = mul i32 %b, 2
  %s1 = add i32 %a, %ab
  %hh = mul i32 %h, 8
  %s2 = add i32 %s1, %hh
  %ii = mul i32 %i, 9
  %s3 = add i32 %s2, %ii
  %jj = mul i32 %j, 10
  %s4 = add i32 %s3, %jj
  %ll = mul i32 %l, 12
  %s5 = add i32 %s4, %ll
  %w = sext i32 %s5 to i64
  %kk = mul i64 %k, 1000000000000
  %r = add i64 %w, %kk
  ret i64 %r
}

define double @sum_doubles(double %a, double %b, double %c, double %d,
                           double %e, double %f, double %g, double %h,
                           double %i, double %j, double %k) {
entry:
  %s1 = fadd double %a, %h
  %ii = fmul double %i, 10.0
  %s2 = fadd double %s1, %ii
  %jj = fmul double %j, 100.0
  %s3 = fadd double %s2, %jj
  %kk = fmul double %k, 1000.0
  %s4 = fadd double %s3, %kk
  ret double %s4
}

define double @mixed(i32 %a, double %b, i8 %c, float %d, i64 %e, double %f,
                     i16 %g, float %h, i32 %i, double %j, double %k,
                     double %l, double %m, double %n, double %o, i32 %p,
                     float %q, i64 %r, double %s) {
entry:
  %cc = sext i8 %c to i32
  %gg = sext i16 %g to i32
  %t1 = add i32 %a, %cc
  %t2 = add i32 %t1, %gg
  %t3 = add i32 %t2, %i
  %t4 = add i32 %t3, %p
  %ints = sitofp i32 %t4 to double
  %e.d = sitofp i64 %e to double
  %r.d = sitofp i64 %r to double
  %dd = fpext float %d to double
  %hd = fpext float %h to double
  %qd = fpext float %q to double
  %x1 = fadd double %ints, %e.d
  %x2 = fadd double %x1, %r.d
  %x3 = fadd double %x2, %b
  %x4 = fadd double %x3, %f
  %x5 = fadd double %x4, %dd
  %x6 = fadd double %x5, %hd
  %x7 = fadd double %x6, %qd
  %x8 = fadd double %x7, %j
  %oo = fmul double %o, 100.0
  %x9 = fadd double %x8, %oo
  %ss = fmul double %s, 1000.0
  %x10 = fadd double %x9, %ss
  ret double %x10
}

define float @last_float(float %a, float %b, float %c, float %d, float %e,
                         float %f, float %g, float %h, float %i, float %j) {
entry:
  %r = fsub float %j, %i
  ret float %r
}

define i32 @call_back(ptr %fn, i32 %x) {
entry:
  %r = call i32 %fn(i32 %x, i32 2, i32 3, i32 4, i32 5, i32 6, i32 7,
                    i32 8, i32 9, i32 10)
  ret i32 %r
}
