; mutable, zeroed and constant globals with padding and pointers

%struct.entry = type { i8, i32, ptr }

@counter = internal global i32 5, align 4
@zeroed = internal global [4 x i64] zeroinitializer, align 8
@.name = private unnamed_addr constant [6 x i8] c"first\00", align 1
@table = internal constant [2 x %struct.entry] [%struct.entry { i8 65, i32 10, ptr @.name }, %struct.entry { i8 66, i32 -20, ptr null }], align 8
@.fmt = private unnamed_addr constant [21 x i8] c"%d %lld %c %d %s %d\0A\00", align 1

define internal void @bump(i32 %by) {
entry:
  %old = load i32, ptr @counter, align 4
  %new = add i32 %old, %by
  store i32 %new, ptr @counter, align 4
  %slot = getelementptr inbounds [4 x i64], ptr @zeroed, i64 0, i64 2
  %wide = sext i32 %new to i64
  store i64 %wide, ptr %slot, align 8
  ret void
}

define i32 @main() {
entry:
  call void @bump(i32 37)
  %count = load i32, ptr @counter, align 4
  %slot = getelementptr inbounds [4 x i64], ptr @zeroed, i64 0, i64 2
  %wide = load i64, ptr %slot, align 8
  %tag.ptr = getelementptr inbounds [2 x %struct.entry], ptr @table, i64 0, i64 1, i32 0
  %tag = load i8, ptr %tag.ptr, align 1
  %tag.int = zext i8 %tag to i32
  %value.ptr = getelementptr inbounds [2 x %struct.entry], ptr @table, i64 0, i64 1, i32 1
  %value = load i32, ptr %value.ptr, align 4
  %name.ptr = getelementptr inbounds %struct.entry, ptr @table, i64 0, i32 2
  %name = load ptr, ptr %name.ptr, align 8
  %null.ptr = getelementptr inbounds %struct.entry, ptr @table, i64 1, i32 2
  %null = load ptr, ptr %null.ptr, align 8
  %is.null = icmp eq ptr %null, null
  %flag = zext i1 %is.null to i32
  %r = call i32 (ptr, ...) @printf(ptr @.fmt, i32 %count, i64 %wide, i32 %tag.int, i32 %value, ptr %name, i32 %flag)
  ret i32 0
}

declare i32 @printf(ptr, ...)
