// GLES 3 shader helpers
#pragma once

#include <GLES3/gl3.h>

#include "Log.h"

namespace xr
{
   inline GLuint CompileShader(GLenum type, const char* source)
   {
      GLuint shader = glCreateShader(type);
      glShaderSource(shader, 1, &source, nullptr);
      glCompileShader(shader);
      GLint ok = 0;
      glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
      if (!ok)
      {
         char log[1024] = {};
         glGetShaderInfoLog(shader, sizeof(log) - 1, nullptr, log);
         XR_LOGE("shader compile failed: %s", log);
         glDeleteShader(shader);
         return 0;
      }
      return shader;
   }

   inline GLuint LinkProgram(const char* vertexSource, const char* fragmentSource)
   {
      GLuint vs = CompileShader(GL_VERTEX_SHADER, vertexSource);
      GLuint fs = CompileShader(GL_FRAGMENT_SHADER, fragmentSource);
      if (vs == 0 || fs == 0)
         return 0;
      GLuint program = glCreateProgram();
      glAttachShader(program, vs);
      glAttachShader(program, fs);
      glBindAttribLocation(program, 0, "aPos");
      glBindAttribLocation(program, 1, "aAttr");
      glLinkProgram(program);
      glDeleteShader(vs);
      glDeleteShader(fs);
      GLint ok = 0;
      glGetProgramiv(program, GL_LINK_STATUS, &ok);
      if (!ok)
      {
         char log[1024] = {};
         glGetProgramInfoLog(program, sizeof(log) - 1, nullptr, log);
         XR_LOGE("program link failed: %s", log);
         glDeleteProgram(program);
         return 0;
      }
      return program;
   }
}
