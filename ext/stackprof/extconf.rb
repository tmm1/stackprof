require 'mkmf'

if RUBY_ENGINE == 'truffleruby'
  File.write('Makefile', dummy_makefile($srcdir).join(""))
  return
end

if (have_func('rb_postponed_job_preregister') ||
    have_func('rb_postponed_job_register_one')) &&
   have_func('rb_profile_frames') &&
   have_func('rb_tracepoint_new') &&
   have_const('RUBY_INTERNAL_EVENT_NEWOBJ')
  wall_timer = RbConfig::CONFIG['host_os'].to_s.include?('darwin') ? 'wall_timer_macos.c' : 'wall_timer_posix.c'
  $srcs = ['stackprof.c', wall_timer]
  create_makefile('stackprof/stackprof')
else
  fail 'missing API: are you using ruby 2.1+?'
end
