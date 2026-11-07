; callers for the abi test, see lib.ll

@.ints = private unnamed_addr constant [6 x i8] c"%lld\0A\00"
@.doubles = private unnamed_addr constant [13 x i8] c"%g %g %g %g\0A\00"
@.many = private unnamed_addr constant [43 x i8] c"%d %d %d %d %d %d %d %d %d %d %g %g %g %d\0A\00"

declare i64 @sum_ints(i32, i32, i32, i32, i32, i32, i32, i32, i32, i32, i64, i32)
declare double @sum_doubles(double, double, double, double, double, double,
                            double, double, double, double, double)
declare double @mixed(i32, double, i8, float, i64, double, i16, float, i32,
                      double, double, double, double, double, double, i32,
                      float, i64, double)
declare float @last_float(float, float, float, float, float, float, float,
                          float, float, float)
declare i32 @call_back(ptr, i32)
declare i32 @printf(ptr, ...)

define i32 @weighted(i32 %a, i32 %b, i32 %c, i32 %d, i32 %e, i32 %f, i32 %g,
                     i32 %h, i32 %i, i32 %j) {
entry:
  %ii = mul i32 %i, 100
  %jj = mul i32 %j, 1000
  %s = add i32 %a, %ii
  %r = add i32 %s, %jj
  ret i32 %r
}

define i32 @main() {
entry:
  %ints = call i64 @sum_ints(i32 1, i32 2, i32 3, i32 4, i32 5, i32 6,
                             i32 7, i32 8, i32 9, i32 10, i64 -3, i32 -12)
  %p1 = call i32 (ptr, ...) @printf(ptr @.ints, i64 %ints)

  %d = call double @sum_doubles(double 1.0, double 2.0, double 3.0,
                                double 4.0, double 5.0, double 6.0,
                                double 7.0, double 8.0, double 0.5,
                                double 0.25, double 0.125)
  %m = call double @mixed(i32 1, double 0.5, i8 -2, float 0.25, i64 100,
                          double 0.125, i16 -300, float 1.5, i32 40,
                          double 2.0, double 0.0, double 0.0, double 0.0,
                          double 0.0, double 3.0, i32 50, float 0.75,
                          i64 -1000, double 4.0)
  %f = call float @last_float(float 1.0, float 2.0, float 3.0, float 4.0,
                              float 5.0, float 6.0, float 7.0, float 8.0,
                              float 9.0, float 12.5)
  %fd = fpext float %f to double
  %cb = call i32 @call_back(ptr @weighted, i32 1)
  %cbd = sitofp i32 %cb to double
  %p2 = call i32 (ptr, ...) @printf(ptr @.doubles, double %d, double %m,
                                    double %fd, double %cbd)

  %p3 = call i32 (ptr, ...) @printf(ptr @.many, i32 1, i32 2, i32 3, i32 4,
                                    i32 5, i32 6, i32 7, i32 8, i32 9, i32 10,
                                    double 1.5, double 2.5, double 3.5,
                                    i32 11)
  ret i32 0
}
