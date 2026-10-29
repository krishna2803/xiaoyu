; things the front end doesn't emit yet: select and phi on structs,
; nested extract/insertvalue, a big struct returned through a pointer,
; unordered float compares, a switch on i64, more floats than fa0-fa7

%struct.inner = type { i16, double }
%struct.outer = type { i32, %struct.inner, [3 x i8] }

@.fmt1 = private unnamed_addr constant [16 x i8] c"%d %d %g %c %c\0A\00"
@.fmt2 = private unnamed_addr constant [13 x i8] c"%d %d %d %d\0A\00"
@.fmt3 = private unnamed_addr constant [7 x i8] c"%g %g\0A\00"

define internal %struct.outer @make(i32 %id, double %weight) {
entry:
  %a = insertvalue %struct.outer undef, i32 %id, 0
  %b = insertvalue %struct.outer %a, i16 -3, 1, 0
  %c = insertvalue %struct.outer %b, double %weight, 1, 1
  %d = insertvalue %struct.outer %c, [3 x i8] c"xyz", 2
  ret %struct.outer %d
}

define internal double @spread(double %a, double %b, double %c, double %d,
                               double %e, double %f, double %g, double %h,
                               double %i, double %j, float %k) {
entry:
  %s1 = fadd double %a, %h
  %s2 = fmul double %i, 10.0
  %s3 = fmul double %j, 100.0
  %kd = fpext float %k to double
  %s4 = fadd double %s1, %s2
  %s5 = fadd double %s4, %s3
  %s6 = fadd double %s5, %kd
  ret double %s6
}

define internal i32 @classify(i64 %n) {
entry:
  switch i64 %n, label %other [
    i64 -1, label %minus
    i64 4294967296, label %big
  ]
minus:
  ret i32 1
big:
  ret i32 2
other:
  ret i32 0
}

define i32 @main() {
entry:
  %first = call %struct.outer @make(i32 7, double 2.5)
  %second = call %struct.outer @make(i32 8, double 0.75)
  %pick = icmp sgt i32 1, 0
  %chosen = select i1 %pick, %struct.outer %second, %struct.outer %first
  br i1 %pick, label %left, label %right

left:
  br label %join

right:
  br label %join

join:
  %merged = phi %struct.outer [ %first, %left ], [ %second, %right ]
  %id = extractvalue %struct.outer %chosen, 0
  %small = extractvalue %struct.outer %merged, 1, 0
  %small.int = sext i16 %small to i32
  %weight = extractvalue %struct.outer %merged, 1, 1
  %name = extractvalue %struct.outer %merged, 2
  %c0 = extractvalue [3 x i8] %name, 0
  %c2 = extractvalue [3 x i8] %name, 2
  %c0.int = zext i8 %c0 to i32
  %c2.int = zext i8 %c2 to i32
  %r1 = call i32 (ptr, ...) @printf(ptr @.fmt1, i32 %id, i32 %small.int, double %weight, i32 %c0.int, i32 %c2.int)

  %nan = fdiv double 0.0, 0.0
  %une = fcmp une double %nan, %nan
  %uno = fcmp uno double %nan, 1.0
  %oeq = fcmp oeq double %nan, %nan
  %ult = fcmp ult double 1.0, 2.0
  %une.int = zext i1 %une to i32
  %uno.int = zext i1 %uno to i32
  %oeq.int = zext i1 %oeq to i32
  %ult.int = zext i1 %ult to i32
  %r2 = call i32 (ptr, ...) @printf(ptr @.fmt2, i32 %une.int, i32 %uno.int, i32 %oeq.int, i32 %ult.int)

  %k1 = call i32 @classify(i64 -1)
  %k2 = call i32 @classify(i64 4294967296)
  %k3 = call i32 @classify(i64 3)
  %k4 = add i32 %k1, %k2
  %r3 = call i32 (ptr, ...) @printf(ptr @.fmt2, i32 %k1, i32 %k2, i32 %k3, i32 %k4)

  %s = call double @spread(double 1.0, double 0.0, double 0.0, double 0.0,
                           double 0.0, double 0.0, double 0.0, double 2.0,
                           double 0.5, double 0.25, float 0.125)
  %f = fptrunc double %s to float
  %fd = fpext float %f to double
  %r4 = call i32 (ptr, ...) @printf(ptr @.fmt3, double %s, double %fd)
  ret i32 0
}

declare i32 @printf(ptr, ...)
